using System;
using System.Collections.Generic;

namespace Atlas
{
    // Pure part of predictive streaming (docs/050 PS-1, PS-2, PS-5, PS-6): time to need (TTV) per viewer and lot, route
    // epochs and cancellation, the priority key (class, weighted TTV), the horizon, the speculative-start budget and the
    // household hurry rule. No game types, so tools/selftest/predict checks it offline and tools/predict-replay.ts (M-1)
    // replays tracks through it. The game binder is Predict.cs.
    //
    // Household rule: this code only orders and times page-ins. A lot still goes live in one step (loader A's publish,
    // docs/023 §9.2 A5); nothing here touches a Sim. Household, selected and unknown-scope Sims are viewers with the
    // smallest weights, so their lots come first, and only a household wait may raise the cost (Hurry).
    public static class PredictCore
    {
        public const int kVersion = 1;
        // viewer kinds; unknown scope counts as household (docs/050 §8)
        public const int kSelected = 0, kHousehold = 1, kUnknown = 2, kCamera = 3;
        // classes, smaller first (docs/050 §4.2): C1 a known target of a household viewer (interaction target, route
        // end, schedule), C2 in the camera's view, C3 the rest inside the horizon
        public const int kC1 = 1, kC2 = 2, kC3 = 3;
        public const float kWalk = 1.5f, kCar = 12f;     // m/s [inferred, docs/050 §12.1; M-1 calibrates]
        public const float kFloorSpeed = 1.5f;           // closing speed of a standing viewer
        public const float kEpochMoveM = 8f;             // a route goal that moves farther than this is a new route
        public const float kQueuedAheadS = 60f;          // per queued interaction ahead of a target [design]
        public const int kMaxTargetsPerViewer = 8;

        public static float Weight(int kind)
        {
            return kind == kSelected ? 1f : kind == kCamera ? 1.5f : 1.25f;
        }

        public sealed class Viewer
        {
            public int Id, Kind;
            public float X, Z;
            public bool Routing;
            public float DestX, DestZ, Remaining, Speed;   // route goal, path metres left, m/s
            public float Vx, Vz;                           // camera pan velocity (m/s)
            public float ViewX, ViewZ;                     // camera look direction (unit, x/z), 0 when unknown
            public int Epoch;                              // set by the planner
        }

        // Seconds until viewer v needs a point within reach of (x, z). Standing: distance outside reach at the floor
        // speed. On a route: the time to the route's closest approach when the point is within reach of the corridor
        // (the path is longer than the straight line by Remaining / line; that factor scales the along-route part),
        // never more than the standing estimate. Camera: the floor speed or the pan speed towards the point.
        public static float Ttv(Viewer v, float x, float z, float reach)
        {
            float dx = x - v.X, dz = z - v.Z, d = (float)Math.Sqrt(dx * dx + dz * dz);
            float gap = Math.Max(0f, d - reach);
            if (v.Kind == kCamera)
            {
                float toward = d > 0.01f ? (v.Vx * dx + v.Vz * dz) / d : 0f;
                return gap / Math.Max(kFloorSpeed, toward);
            }
            float standing = gap / kFloorSpeed;
            if (!v.Routing || v.Speed <= 0f) return standing;
            float sx = v.DestX - v.X, sz = v.DestZ - v.Z, len2 = sx * sx + sz * sz;
            float t = len2 > 0.01f ? Math.Max(0f, Math.Min(1f, (dx * sx + dz * sz) / len2)) : 0f;
            float px = v.X + t * sx - x, pz = v.Z + t * sz - z, lateral = (float)Math.Sqrt(px * px + pz * pz);
            if (lateral > reach) return standing;
            float line = (float)Math.Sqrt(len2), factor = line > 1f ? Math.Max(1f, v.Remaining / line) : 1f;
            float along = Math.Max(0f, t * line * factor - (float)Math.Sqrt(Math.Max(0f, reach * reach - lateral * lateral)));
            return Math.Min(standing, along / v.Speed);
        }

        // ETA of a route's goal (PS-2): path metres / speed; walking when the speed is unknown
        public static float Eta(float remainingM, float speed)
        {
            return Math.Max(0f, remainingM) / (speed > 0f ? speed : kWalk);
        }

        public static bool InView(Viewer cam, float x, float z, float reach)
        {
            float dx = x - cam.X, dz = z - cam.Z, d = (float)Math.Sqrt(dx * dx + dz * dz);
            if (d > reach) return false;
            if (cam.ViewX == 0f && cam.ViewZ == 0f) return true;
            return d < 1f || (dx * cam.ViewX + dz * cam.ViewZ) / d > 0.5f;   // within 60 degrees of the look direction
        }

        public sealed class Pick
        {
            public ulong Id;
            public int Cls, Viewer;
            public float Ttv, Key;          // TTV of the viewer that set Key; Key = weight x TTV
            public string Why;
        }

        sealed class Target { public ulong Lot; public float EtaS; public int Epoch; }
        sealed class Seen { public float DestX, DestZ; public bool Routing; public ulong Head; public int Epoch; public List<Target> Targets = new List<Target>(); }

        // One planner per world. Every second: Begin, View per viewer, Want per known target, Add per lot not yet paged
        // in, then Plan. Cancelled lists the lots whose only reason went stale this round (route or target changed).
        public sealed class Planner
        {
            readonly Dictionary<int, Seen> mSeen = new Dictionary<int, Seen>();
            readonly List<Viewer> mViewers = new List<Viewer>();
            readonly Dictionary<ulong, float[]> mLots = new Dictionary<ulong, float[]>();
            readonly Dictionary<ulong, bool> mWanted = new Dictionary<ulong, bool>();
            public readonly List<ulong> Cancelled = new List<ulong>();
            public int Epochs, Plans, Stale;

            public int ViewerCount { get { return mSeen.Count; } }
            public int LotCount { get { return mLots.Count; } }

            public void Begin() { mViewers.Clear(); mLots.Clear(); Cancelled.Clear(); }

            // head: the lot of the viewer's head interaction target (0 none). A new route goal (moved > kEpochMoveM, or
            // routing started or stopped) or a new head target bumps the viewer's epoch and drops its old targets.
            public void View(Viewer v, ulong head)
            {
                Seen s;
                if (!mSeen.TryGetValue(v.Id, out s)) { s = new Seen(); s.Routing = v.Routing; s.DestX = v.DestX; s.DestZ = v.DestZ; s.Head = head; mSeen[v.Id] = s; }
                else
                {
                    float dx = v.DestX - s.DestX, dz = v.DestZ - s.DestZ;
                    bool moved = v.Routing != s.Routing || (v.Routing && dx * dx + dz * dz > kEpochMoveM * kEpochMoveM) || head != s.Head;
                    if (moved && v.Kind != kCamera)
                    {
                        s.Epoch++; Epochs++;
                        foreach (Target t in s.Targets) if (!Cancelled.Contains(t.Lot)) Cancelled.Add(t.Lot);
                        s.Targets.Clear();
                    }
                    s.Routing = v.Routing; s.DestX = v.DestX; s.DestZ = v.DestZ; s.Head = head;
                }
                v.Epoch = s.Epoch;
                mViewers.Add(v);
            }

            // a known target of viewer id: the lot it will need in about etaS seconds (C1)
            public void Want(int viewerId, ulong lot, float etaS)
            {
                Seen s;
                if (lot == 0 || !mSeen.TryGetValue(viewerId, out s)) return;
                foreach (Target t in s.Targets) if (t.Lot == lot) { t.EtaS = Math.Min(t.EtaS, etaS); t.Epoch = s.Epoch; return; }
                if (s.Targets.Count >= kMaxTargetsPerViewer) return;
                Target n = new Target(); n.Lot = lot; n.EtaS = Math.Max(0f, etaS); n.Epoch = s.Epoch;
                s.Targets.Add(n);
            }

            public void Add(ulong lot, float x, float z) { mLots[lot] = new float[] { x, z }; }

            // Lots needed within horizonS (reach: the distance at which a viewer needs a lot; camReach: the camera's view
            // distance for C2), ordered by (class, weighted TTV). A target lot no longer in the lot set (paged in) is
            // forgotten; a cancelled lot that is still a target or within the horizon is taken off Cancelled.
            public List<Pick> Plan(float reach, float camReach, float horizonS)
            {
                Plans++;
                mWanted.Clear();
                List<Pick> r = new List<Pick>();
                Dictionary<ulong, Pick> best = new Dictionary<ulong, Pick>();
                foreach (KeyValuePair<int, Seen> kv in mSeen)
                {
                    kv.Value.Targets.RemoveAll(delegate(Target t) { return !mLots.ContainsKey(t.Lot); });
                    Viewer v = mViewers.Find(delegate(Viewer w) { return w.Id == kv.Key; });
                    if (v == null) continue;
                    foreach (Target t in kv.Value.Targets)
                    {
                        if (t.EtaS > horizonS) continue;
                        Offer(best, t.Lot, kC1, v.Id, t.EtaS, Weight(v.Kind) * t.EtaS, "target");
                    }
                }
                foreach (KeyValuePair<ulong, float[]> lot in mLots)
                {
                    float x = lot.Value[0], z = lot.Value[1];
                    foreach (Viewer v in mViewers)
                    {
                        float ttv = Ttv(v, x, z, v.Kind == kCamera ? camReach : reach);
                        if (ttv > horizonS) continue;
                        int cls = v.Kind == kCamera && InView(v, x, z, camReach) ? kC2 : kC3;
                        Offer(best, lot.Key, cls, v.Id, ttv, Weight(v.Kind) * ttv, v.Kind == kCamera ? "camera" : v.Routing ? "route" : "near");
                    }
                }
                foreach (Pick p in best.Values) { r.Add(p); mWanted[p.Id] = true; }
                r.Sort(delegate(Pick a, Pick b) { return a.Cls != b.Cls ? a.Cls.CompareTo(b.Cls) : a.Key != b.Key ? a.Key.CompareTo(b.Key) : a.Id.CompareTo(b.Id); });
                Cancelled.RemoveAll(delegate(ulong id) { return mWanted.ContainsKey(id); });
                Stale += Cancelled.Count;
                return r;
            }

            static void Offer(Dictionary<ulong, Pick> best, ulong id, int cls, int viewer, float ttv, float key, string why)
            {
                Pick p;
                if (best.TryGetValue(id, out p) && (p.Cls < cls || (p.Cls == cls && p.Key <= key))) return;
                if (p == null) { p = new Pick(); p.Id = id; best[id] = p; }
                p.Cls = cls; p.Viewer = viewer; p.Ttv = ttv; p.Key = key; p.Why = why;
            }

            // a viewer gone (Sim destroyed, left the household): its record and targets go
            public void Forget(int viewerId) { mSeen.Remove(viewerId); }

            // world quit: everything goes
            public void Clear() { mSeen.Clear(); mViewers.Clear(); mLots.Clear(); mWanted.Clear(); Cancelled.Clear(); Epochs = Plans = Stale = 0; }
        }

        // PS-5: one budget for speculative work. A speculative (predicted, no reactive reason) page-in starts only when
        // nothing is in flight, the last ticks stayed under the frame target and at most one start per minStartGapMs.
        // Atomic steps (R-9 strip, LR-3 enter, region shell; not wired yet) take a tick of their own: TryAtomic says
        // whether this tick may run one. Reactive page-ins (a household reason) never wait for the budget.
        public sealed class Budget
        {
            public float TargetTickMs = 40f, SimMsPerTick = 3f;
            public int MinStartGapMs = 1000;
            float mAvgTick = -1f;
            long mLastStartMs = long.MinValue / 2, mAtomicTick = -1;
            public int Starts, Deferred, Atomics, AtomicsDeferred;

            public void Sample(float tickMs) { mAvgTick = mAvgTick < 0f ? tickMs : mAvgTick * 0.8f + tickMs * 0.2f; }
            public float AvgTick { get { return mAvgTick; } }

            public bool AllowSpeculative(long nowMs, bool inFlight)
            {
                bool ok = !inFlight && nowMs - mLastStartMs >= MinStartGapMs && (mAvgTick < 0f || mAvgTick <= TargetTickMs);
                if (ok) { mLastStartMs = nowMs; Starts++; } else Deferred++;
                return ok;
            }

            // tick: a counter of sim ticks; spent: sim ms already used by page-in slices this tick
            public bool TryAtomic(long tick, float spentMs)
            {
                if (tick == mAtomicTick || spentMs > 0f) { AtomicsDeferred++; return false; }
                mAtomicTick = tick; Atomics++;
                return true;
            }
        }

        // PS-5 hurry rule (docs/050 §3.3): 0 = keep loader A's budget, 1 = finish now (loader A releases everything at
        // once). Only a household wait hurries; hurryMs = 0 hurries at once; a negative wait (unknown) never hurries.
        public static int Hurry(bool householdWaits, double waitedMs, int hurryMs)
        {
            return householdWaits && waitedMs >= 0 && waitedMs >= hurryMs ? 1 : 0;
        }

        // Speculative work (planning, read-ahead, speculative page-ins) only in live, unpaused play with no rebase running:
        // pause / CAS / build / menu gating (s3 rule) and review F4, F12.
        public static bool SpeculativeAllowed(bool live, bool paused, bool cas, bool build, bool rebaseBusy)
        {
            return live && !paused && !cas && !build && !rebaseBusy;
        }

        // Viewer ids: monotonic, never reused after a viewer goes (review F19); Clear at world quit.
        public sealed class Ids
        {
            readonly Dictionary<ulong, int> mIds = new Dictionary<ulong, int>();
            int mNext;
            public int Count { get { return mIds.Count; } }
            public int Get(ulong key) { int id; if (!mIds.TryGetValue(key, out id)) { id = ++mNext; mIds[key] = id; } return id; }
            public bool Remove(ulong key, out int id) { return mIds.TryGetValue(key, out id) && mIds.Remove(key); }
            public List<ulong> Keys() { return new List<ulong>(mIds.Keys); }
            public void Clear() { mIds.Clear(); mNext = 0; }
        }

        // A page-in reason that is a household wait: not speculative ("predict ..."), not a camera, mode or command reason.
        public static bool HouseholdReason(string why)
        {
            return why != null && !why.StartsWith("predict") && why != "edit town" && why != "build mode" && why != "camera near"
                && why != "future world" && why != "command";
        }

        // One page-in in flight. A speculative one that a household Sim then needs is promoted in place: its reason becomes
        // the household reason and the HurryMs clock starts at the promotion (the household wait starts then).
        public sealed class InFlight
        {
            public string Why; public double StartMs; public bool Promoted;
            public InFlight(string why, double nowMs) { Why = why; StartMs = nowMs; }
            public bool Promote(string householdWhy, double nowMs)
            {
                if (Promoted || HouseholdReason(Why) || !HouseholdReason(householdWhy)) return false;
                Why = householdWhy; StartMs = nowMs; Promoted = true; return true;
            }
            public bool Hurry(double nowMs, int hurryMs) { return PredictCore.Hurry(HouseholdReason(Why), nowMs - StartMs, hurryMs) == 1; }
        }

        // ---- keep, don't drop (Rodney 2026-11-27, docs/050 §13) ----
        // Every household location stays at full detail while memory allows. Demotion starts only when the free
        // headroom (largest free block plus what the heaps can reuse, docs/049 §5) falls below TriggerMB, runs in slices
        // of at most SliceMs of main-thread time, and stops at ResumeMB (at TriggerMB when the candidates cannot reach ResumeMB). Order: outer content rings of the locations
        // viewed longest ago, then render-only data of non-camera locations (down to sim-only), then far stand-ins.
        // Sim-required data of a household location is never a candidate, nor is anything that frees no address space
        // in this process (script objects: the Mono heap never shrinks; data in the 64-bit host or bridge). Within a
        // rank, the most address space per main-thread ms of the location viewed longest ago goes first. Promotion runs
        // when headroom is ResumeMB + PromoteMarginMB or more: the most likely next camera targets first.
        public const int kOuterRing = 0, kRenderOnly = 1, kStandIn = 2, kSimRequired = 3;

        public sealed class Item
        {
            public int Id, Loc, Kind;
            public bool Household, CameraLoc;   // the location holds a household Sim / is where the camera is
            public float AddrMB;                 // address space it returns to this process when demoted (0: script, host, bridge)
            public float FreeMs, RestoreS;       // main-thread ms to demote; loader seconds to promote again
            public long LastViewMs;              // the camera was last at its location
            public float Likely;                 // promotion order: larger = more likely the next camera target
            public bool Demoted;
        }

        public sealed class Retention
        {
            public float TriggerMB = 1200f, ResumeMB = 1400f, PromoteMarginMB = 150f, SliceMs = 4f;
            public bool Demoting;
            public int Slices, Demotions, Promotions, Refused;

            public static bool Candidate(Item it)
            {
                if (it.Demoted || it.AddrMB <= 0f) return false;
                if (it.Kind == kSimRequired) return false;                     // sim-required data: never by this policy
                if (it.CameraLoc) return false;                                // the camera's location is being viewed: keeps all
                return true;
            }

            // one slice: the items to demote now (marked Demoted), given the measured headroom
            public List<Item> Demote(List<Item> items, float headroomMB, long nowMs)
            {
                List<Item> r = new List<Item>();
                if (!Demoting && headroomMB < TriggerMB) Demoting = true;
                if (Demoting && headroomMB >= ResumeMB) Demoting = false;
                if (!Demoting) return r;
                List<Item> c = items.FindAll(Candidate);
                c.Sort(delegate(Item a, Item b)
                {
                    if (a.Kind != b.Kind) return a.Kind.CompareTo(b.Kind);
                    double sa = Score(a, nowMs), sb = Score(b, nowMs);
                    return sa != sb ? sb.CompareTo(sa) : a.Id.CompareTo(b.Id);
                });
                // the resume mark when the candidates can reach it, else only the trigger: demoting data that cannot
                // reach the resume mark anyway would cost a later wait for nothing
                float reach = headroomMB; foreach (Item it in c) reach += it.AddrMB;
                float target = reach >= ResumeMB ? ResumeMB : TriggerMB;
                float ms = 0f, free = headroomMB;
                foreach (Item it in c)
                {
                    if (free >= target) break;
                    if (r.Count > 0 && ms + it.FreeMs > SliceMs) break;
                    it.Demoted = true; r.Add(it); ms += it.FreeMs; free += it.AddrMB; Demotions++;
                }
                if (r.Count > 0) Slices++;
                if (free >= target) Demoting = false;
                return r;
            }

            // address space per main-thread ms, times the age of the last view in minutes (+1)
            public static double Score(Item it, long nowMs)
            {
                double age = Math.Max(0, nowMs - it.LastViewMs) / 60000.0;
                return it.AddrMB / Math.Max(0.1, it.FreeMs) * (1.0 + age);
            }

            // promotion: demoted items, most likely first, while headroom stays at or above ResumeMB after each
            public List<Item> Promote(List<Item> items, float headroomMB)
            {
                List<Item> r = new List<Item>();
                if (Demoting || headroomMB < ResumeMB + PromoteMarginMB) return r;
                List<Item> d = items.FindAll(delegate(Item it) { return it.Demoted; });
                d.Sort(delegate(Item a, Item b) { return a.Likely != b.Likely ? b.Likely.CompareTo(a.Likely) : a.Id.CompareTo(b.Id); });
                float free = headroomMB;
                foreach (Item it in d)
                {
                    if (free - it.AddrMB < ResumeMB) { Refused++; continue; }
                    it.Demoted = false; r.Add(it); free -= it.AddrMB; Promotions++;
                }
                return r;
            }

            // speculative page-ins create script objects (Mono high-water for good): none while demoting or near the trigger
            public bool AllowsSpeculative(float headroomMB) { return !Demoting && headroomMB >= TriggerMB + PromoteMarginMB; }
        }

        // log limiter: the first n lines per code, then counted
        public sealed class Limiter
        {
            readonly Dictionary<string, int> mN = new Dictionary<string, int>();
            public int Suppressed;
            public bool Take(string code, int n)
            {
                int k; mN.TryGetValue(code, out k); mN[code] = ++k;
                if (k <= n) return true;
                Suppressed++;
                return false;
            }
            public void Clear() { mN.Clear(); Suppressed = 0; }
            public int Codes { get { return mN.Count; } }
        }
    }
}
