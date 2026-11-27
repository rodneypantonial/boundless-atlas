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

    static PredictCore.Item Item(int id, int loc, int kind, float mb, float ms, long lastView, bool camera)
    {
        PredictCore.Item i = new PredictCore.Item(); i.Id = id; i.Loc = loc; i.Kind = kind; i.AddrMB = mb; i.FreeMs = ms; i.RestoreS = mb / 10f;
        i.LastViewMs = lastView; i.CameraLoc = camera; i.Household = true; return i;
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

        // ---- review F4, F12: speculative work only in live, unpaused play with no rebase ----
        Check(PredictCore.SpeculativeAllowed(true, false, false, false, false), "gate: live play allows");
        Check(!PredictCore.SpeculativeAllowed(true, true, false, false, false) && !PredictCore.SpeculativeAllowed(true, false, true, false, false)
            && !PredictCore.SpeculativeAllowed(true, false, false, true, false) && !PredictCore.SpeculativeAllowed(false, false, false, false, false)
            && !PredictCore.SpeculativeAllowed(true, false, false, false, true), "gate: paused, CAS, build, menus (not live), rebase busy all refuse");

        // ---- review F19: viewer ids never reused ----
        PredictCore.Ids ids = new PredictCore.Ids();
        int ia = ids.Get(100), ib = ids.Get(200), gone;
        Check(ids.Remove(100, out gone) && gone == ia && ids.Get(200) == ib, "ids: remove returns the id, others keep theirs");
        int ic = ids.Get(300);
        Check(ic != ib && ic != ia && ids.Get(100) != ia && ids.Count == 3, "ids: a new viewer after a removal gets a fresh id");
        ids.Clear();
        Check(ids.Count == 0 && ids.Get(5) == 1, "ids: clear at world quit");

        // ---- in-flight promotion: a speculative page-in a household Sim then needs ----
        PredictCore.InFlight f = new PredictCore.InFlight("predict C1 route ttv=9.0", 0);
        Check(!f.Hurry(5000, 2000), "speculative in flight: never hurried");
        Check(!f.Promote("camera near", 400) && !f.Promote(null, 400) && !f.Promote("predict C2 camera ttv=1.0", 400) && f.Why.StartsWith("predict"), "camera, empty or speculative reasons do not promote");
        Check(f.Promote("household route", 500) && f.Why == "household route" && f.Promoted, "household need promotes in place");
        Check(!f.Hurry(2400, 2000) && f.Hurry(2500, 2000), "HurryMs counts from the promotion");
        Check(!f.Promote("household target", 900) && f.Why == "household route", "promotes once");
        PredictCore.InFlight h = new PredictCore.InFlight("household route", 0);
        Check(!h.Promote("household target", 100) && h.Hurry(2000, 2000), "household page-in: no promotion, hurried from its start");

        // ---- keep, don't drop ----
        PredictCore.Retention ret = new PredictCore.Retention();
        List<PredictCore.Item> items = new List<PredictCore.Item>();
        // location 1: camera, viewed now; location 2: viewed 10 min ago; location 3: viewed 2 min ago
        items.Add(Item(1, 1, PredictCore.kOuterRing, 40, 1, 0, true));
        items.Add(Item(2, 1, PredictCore.kRenderOnly, 30, 1, 0, true));
        items.Add(Item(3, 1, PredictCore.kSimRequired, 50, 1, 0, true));
        items.Add(Item(4, 2, PredictCore.kOuterRing, 40, 1, -600000, false));
        items.Add(Item(5, 2, PredictCore.kRenderOnly, 30, 1, -600000, false));
        items.Add(Item(6, 2, PredictCore.kSimRequired, 50, 1, -600000, false));
        items.Add(Item(7, 3, PredictCore.kOuterRing, 40, 1, -120000, false));
        items.Add(Item(8, 3, PredictCore.kStandIn, 10, 1, -120000, false));
        items.Add(Item(9, 3, PredictCore.kOuterRing, 0, 1, -120000, false));   // lives in the host: frees nothing here
        items.Add(Item(10, 2, PredictCore.kStandIn, 100, 1, -600000, false));
        Check(ret.Demote(items, 1500, 0).Count == 0 && !ret.Demoting, "above the trigger: keep everything");
        List<PredictCore.Item> s1 = ret.Demote(items, 1150, 0);
        Check(s1.Count == 2 && s1[0].Id == 4 && s1[1].Id == 7 && !ret.Demoting, "resume out of reach (1150 + 220 < 1400): stop at the trigger, oldest view first");
        items[3].Demoted = items[6].Demoted = false;
        List<PredictCore.Item> s2 = ret.Demote(items, 1190, 0);
        Check(s2.Count == 4 && s2[0].Id == 4 && s2[1].Id == 7 && s2[2].Id == 5 && s2[3].Id == 10 && !ret.Demoting, "resume reachable: outer rings, render data, then the stand-in with the best MB x age, up to the resume mark");
        items[3].Demoted = items[6].Demoted = items[4].Demoted = items[9].Demoted = false;
        ret.SliceMs = 2;
        List<PredictCore.Item> s3 = ret.Demote(items, 1190, 0);
        Check(s3.Count == 2 && ret.Demoting, "a 2 ms slice stops after two items, still demoting");
        List<PredictCore.Item> s4 = ret.Demote(items, 1270, 0);
        Check(s4.Count == 2 && s4[0].Id == 5 && s4[1].Id == 10 && !items[7].Demoted && !ret.Demoting, "next slice: render data, then the big old stand-in; the small one stays");
        Check(!items[0].Demoted && !items[1].Demoted && !items[2].Demoted && !items[5].Demoted && !items[8].Demoted, "never: sim-required, the camera's location, host data");
        Check(ret.Demote(items, 1400, 0).Count == 0 && !ret.Demoting, "at the resume mark: nothing to do");
        Check(!ret.AllowsSpeculative(1300) && ret.AllowsSpeculative(1400), "no speculative script objects near the trigger");
        items[3].Likely = 1; items[6].Likely = 5;   // camera most likely to location 3, then 2 (ids 7 and 4)
        Check(ret.Promote(items, 1500).Count == 0, "below resume + margin: no promotion");
        List<PredictCore.Item> up = ret.Promote(items, 1600);
        Check(up.Count >= 1 && up[0].Id == 7 && up.TrueForAll(delegate(PredictCore.Item x) { return !x.Demoted; }), "promotion: the likeliest camera target first");
        float after = 1600; foreach (PredictCore.Item x in up) after -= x.AddrMB;
        Check(after >= ret.ResumeMB, "promotion stops before headroom falls under resume");

        PredictCore.Limiter l = new PredictCore.Limiter();
        int taken = 0; for (int i = 0; i < 9; i++) if (l.Take("pick", 5)) taken++;
        Check(taken == 5 && l.Suppressed == 4 && l.Take("other", 5) && l.Codes == 2, "limiter: first five per code");
        l.Clear();
        Check(l.Codes == 0 && l.Suppressed == 0, "limiter cleared");

        Console.WriteLine("predict core self-check: " + (sFails == 0 ? "PASS" : "FAIL") + " " + sChecks + " checks, " + sFails + " failed");
        return sFails == 0 ? 0 : 1;
    }
}
