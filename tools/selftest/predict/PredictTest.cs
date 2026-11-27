// Offline self-check of mods/atlas/src/PredictCore.cs (docs/050 PS-1, PS-2, PS-5, PS-6): TTV, ETA, view test, route
// epochs and cancellation, priority order, horizon, forgetting paged-in targets, budget, hurry, log limiter.
using System;
using System.Collections.Generic;
using Atlas;

static class PredictTest
{
    static int sChecks, sFails;
    static void Check(bool ok, string what) { sChecks++; if (!ok) { sFails++; Console.WriteLine("FAIL " + what); } }
    static bool Near(float a, float b, float eps) { return Math.Abs(a - b) <= eps; }

    static PredictCore.Viewer Sim(int id, int kind, float x, float z)
    {
        PredictCore.Viewer v = new PredictCore.Viewer(); v.Id = id; v.Kind = kind; v.X = x; v.Z = z; return v;
    }
    static PredictCore.Viewer Route(int id, int kind, float x, float z, float dx, float dz, float remaining, float speed)
    {
        PredictCore.Viewer v = Sim(id, kind, x, z); v.Routing = true; v.DestX = dx; v.DestZ = dz; v.Remaining = remaining; v.Speed = speed; return v;
    }

    static int Main()
    {
        // ---- TTV and ETA ----
        PredictCore.Viewer s = Sim(1, PredictCore.kHousehold, 0, 0);
        Check(Near(PredictCore.Ttv(s, 100, 0, 50), 50f / PredictCore.kFloorSpeed, 0.01f), "standing: distance outside reach at the floor speed");
        Check(PredictCore.Ttv(s, 30, 0, 50) == 0f, "inside reach: 0");
        PredictCore.Viewer r = Route(2, PredictCore.kHousehold, 0, 0, 1000, 0, 1000, 12);
        float exp = (600f - (float)Math.Sqrt(50 * 50 - 20 * 20)) / 12f;
        Check(Near(PredictCore.Ttv(r, 600, 20, 50), exp, 0.05f), "route: along-corridor time to the reach circle");
        PredictCore.Viewer r2 = Route(3, PredictCore.kHousehold, 0, 0, 1000, 0, 2000, 12);
        Check(PredictCore.Ttv(r2, 600, 20, 50) > 1.9f * exp, "route: a path twice the line takes twice as long");
        Check(Near(PredictCore.Ttv(r, 600, 300, 50), PredictCore.Ttv(s, 600, 300, 50), 0.01f), "off the corridor: standing estimate");
        Check(PredictCore.Ttv(r, -200, 0, 50) == PredictCore.Ttv(s, -200, 0, 50), "behind the Sim: standing estimate");
        PredictCore.Viewer cam = Sim(9, PredictCore.kCamera, 0, 0); cam.Vx = 10; cam.ViewX = 1;
        Check(Near(PredictCore.Ttv(cam, 300, 0, 100), 20f, 0.01f), "camera panning towards: gap / pan speed");
        Check(Near(PredictCore.Ttv(cam, -300, 0, 100), 200f / PredictCore.kFloorSpeed, 0.01f), "camera panning away: floor speed");
        Check(Near(PredictCore.Eta(120, 12), 10f, 0.001f) && Near(PredictCore.Eta(15, 0), 10f, 0.001f) && PredictCore.Eta(-5, 12) == 0f, "ETA");
        Check(PredictCore.InView(cam, 100, 10, 200) && !PredictCore.InView(cam, -100, 0, 200) && !PredictCore.InView(cam, 300, 0, 200), "view cone and reach");
        PredictCore.Viewer cam0 = Sim(8, PredictCore.kCamera, 0, 0);
        Check(PredictCore.InView(cam0, -100, 0, 200), "unknown look direction: any direction");
        Check(PredictCore.Weight(PredictCore.kSelected) < PredictCore.Weight(PredictCore.kHousehold) && PredictCore.Weight(PredictCore.kHousehold) == PredictCore.Weight(PredictCore.kUnknown)
            && PredictCore.Weight(PredictCore.kUnknown) < PredictCore.Weight(PredictCore.kCamera), "weights: selected, household = unknown scope, camera");

        // ---- planner: order, classes, horizon ----
        PredictCore.Planner p = new PredictCore.Planner();
        p.Begin();
        p.View(Sim(1, PredictCore.kSelected, 0, 0), 0);
        p.View(Sim(2, PredictCore.kHousehold, 1000, 0), 0);
        PredictCore.Viewer c = Sim(9, PredictCore.kCamera, 0, 0); c.ViewX = 0; c.ViewZ = 1;
        p.View(c, 0);
        p.Add(10, 0, 80);      // near the selected Sim and in the camera's view
        p.Add(11, 1000, 80);   // the same distance from the household Sim
        p.Add(12, 0, 5000);    // far from everyone
        p.Add(13, 3000, 0);    // far, but a target of the selected Sim
        p.Want(1, 13, 20);
        List<PredictCore.Pick> plan = p.Plan(50, 200, 30);
        Check(plan.Count == 3 && plan[0].Id == 13 && plan[0].Cls == PredictCore.kC1, "C1 target first, far lots outside the horizon dropped");
        Check(plan[1].Id == 10 && plan[1].Cls == PredictCore.kC2, "camera view second (C2)");
        Check(plan[2].Id == 11 && plan[2].Cls == PredictCore.kC3 && plan[2].Viewer == 2, "household-near third");
        List<PredictCore.Pick> shortH = p.Plan(50, 200, 10);
        Check(shortH.Count == 1 && shortH[0].Id == 10, "a 10 s horizon drops the 20 s target and the 20 s household lot, keeps the camera's");

        // selected before household at the same TTV
        p.Begin();
        p.View(Sim(1, PredictCore.kSelected, 0, 0), 0); p.View(Sim(2, PredictCore.kHousehold, 1000, 0), 0);
        p.Add(20, 1000, 120); p.Add(21, 0, 120);
        plan = p.Plan(50, 200, 120);
        Check(plan.Count == 2 && plan[0].Id == 21 && plan[1].Id == 20, "weights order equal TTVs: the selected Sim's lot first");

        // ---- epochs and cancellation ----
        PredictCore.Planner q = new PredictCore.Planner();
        q.Begin(); q.View(Route(1, PredictCore.kHousehold, 0, 0, 500, 0, 500, 1.5f), 0); q.Add(30, 500, 0); q.Want(1, 30, 10); q.Plan(50, 200, 30);
        q.Begin(); q.View(Route(1, PredictCore.kHousehold, 10, 0, 503, 0, 493, 1.5f), 0); q.Add(30, 500, 0); List<PredictCore.Pick> keep = q.Plan(50, 200, 30);
        Check(q.Epochs == 0 && keep.Count == 1 && keep[0].Cls == PredictCore.kC1 && q.Cancelled.Count == 0, "a goal moving less than 8 m keeps the route and its target");
        q.Begin(); q.View(Route(1, PredictCore.kHousehold, 20, 0, 0, 900, 900, 1.5f), 0); q.Add(30, 500, 0); q.Add(31, 0, 900);
        List<PredictCore.Pick> re = q.Plan(50, 200, 30);
        Check(q.Epochs == 1 && q.Cancelled.Count == 1 && q.Cancelled[0] == 30, "a new route goal cancels the old target");
        Check(!re.Exists(delegate(PredictCore.Pick x) { return x.Id == 30 && x.Cls == PredictCore.kC1; }), "the old target is no longer C1");
        q.Begin(); q.View(Sim(1, PredictCore.kHousehold, 20, 0), 77); q.Add(30, 500, 0);
        q.Plan(50, 200, 30);
        Check(q.Epochs == 2, "routing stopped plus a new head target: a new epoch");
        q.Begin(); q.View(Sim(1, PredictCore.kHousehold, 470, 0), 77); q.Want(1, 30, 0); q.Add(30, 500, 0);
        q.View(Sim(1, PredictCore.kHousehold, 470, 0), 78);
        List<PredictCore.Pick> near = q.Plan(50, 200, 30);
        Check(q.Cancelled.Count == 0 && near.Count == 1 && near[0].Id == 30, "a cancelled lot still within the horizon is not cancelled");
        q.Begin(); q.View(Sim(1, PredictCore.kHousehold, 0, 0), 78); q.Want(1, 40, 5); q.Add(41, 900, 900);
        Check(q.Plan(50, 200, 30).Count == 0, "a target that is no longer a candidate (paged in) is forgotten");
        for (int i = 0; i < 20; i++) q.Want(1, (ulong)(100 + i), 1);
        q.Begin(); q.View(Sim(1, PredictCore.kHousehold, 0, 0), 78); for (int i = 0; i < 20; i++) q.Add((ulong)(100 + i), 5000, 5000);
        Check(q.Plan(50, 200, 30).Count == PredictCore.kMaxTargetsPerViewer, "targets per viewer are capped");
        q.Forget(1);
        Check(q.ViewerCount == 0, "a gone viewer is forgotten");
        q.Clear();
        Check(q.ViewerCount == 0 && q.LotCount == 0 && q.Epochs == 0 && q.Cancelled.Count == 0, "world quit clears everything");

        // ---- budget ----
        PredictCore.Budget b = new PredictCore.Budget();
        Check(b.AllowSpeculative(0, false), "first speculative start allowed");
        Check(!b.AllowSpeculative(500, false), "second start within the gap deferred");
        Check(!b.AllowSpeculative(2000, true), "nothing starts while a page-in is in flight");
        for (int i = 0; i < 20; i++) b.Sample(80);
        Check(!b.AllowSpeculative(5000, false), "slow ticks defer speculative starts");
        for (int i = 0; i < 40; i++) b.Sample(20);
        Check(b.AllowSpeculative(6000, false) && b.Starts == 2 && b.Deferred == 3, "fast ticks allow again; counters");
        Check(b.TryAtomic(1, 0) && !b.TryAtomic(1, 0) && !b.TryAtomic(2, 0.5f) && b.TryAtomic(3, 0), "one atomic step per tick, never after slices");
        Check(PredictCore.Hurry(true, 2000, 2000) == 1 && PredictCore.Hurry(true, 1999, 2000) == 0 && PredictCore.Hurry(false, 99999, 2000) == 0
            && PredictCore.Hurry(true, 0, 0) == 1 && PredictCore.Hurry(true, -1, 0) == 0, "hurry: household waits only, at the threshold");

        PredictCore.Limiter l = new PredictCore.Limiter();
        int taken = 0; for (int i = 0; i < 9; i++) if (l.Take("pick", 5)) taken++;
        Check(taken == 5 && l.Suppressed == 4 && l.Take("other", 5) && l.Codes == 2, "limiter: first five per code");
        l.Clear();
        Check(l.Codes == 0 && l.Suppressed == 0, "limiter cleared");

        Console.WriteLine("predict core self-check: " + (sFails == 0 ? "PASS" : "FAIL") + " " + sChecks + " checks, " + sFails + " failed");
        return sFails == 0 ? 0 : 1;
    }
}
