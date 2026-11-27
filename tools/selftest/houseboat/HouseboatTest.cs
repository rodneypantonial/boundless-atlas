using System;
using Atlas;

// Offline self-check of mods/atlas/src/HouseboatCore.cs (docs/057 §6 HB-0..HB-2): switch defaults, the points a household
// test sees for a Sim on a houseboat, the hull scope (unknown and vacant count as household), the slide refusal and the
// strip verdict against the physics root. run.ts also compiles mutants of HouseboatCore.cs and requires each to fail.
static class HouseboatTest
{
    static int sChecks, sFails;
    static void Check(bool ok, string what) { sChecks++; if (!ok) { sFails++; Console.WriteLine("FAIL " + what); } }

    static HouseboatCore.Hull Npc()
    {
        HouseboatCore.Hull h = new HouseboatCore.Hull();
        h.Known = true; h.LotKnown = true;
        return h;
    }

    static int Main()
    {
        // switches: -1 (no atlas.asi, group missing) = default; guards default on
        Check(HouseboatCore.On(-1, true), "unknown switch keeps a default-on guard on");
        Check(!HouseboatCore.On(-1, false), "unknown switch keeps a default-off feature off");
        Check(!HouseboatCore.On(0, true), "0 turns a guard off");
        Check(HouseboatCore.On(1, false) && HouseboatCore.On(2, false), "any non-zero turns it on");

        // HB-0 points
        bool unk;
        float[] p = HouseboatCore.Points(100f, 200f, false, false, 0f, 0f, false, 0f, 0f, true, out unk);
        Check(p.Length == 2 && p[0] == 100f && p[1] == 200f && !unk, "land Sim: the raw point only");
        p = HouseboatCore.Points(4100f, 8210f, true, true, 5000f, 6000f, true, 5001f, 6001f, true, out unk);
        Check(p.Length == 4 && p[0] == 4100f && p[1] == 8210f && p[2] == 5000f && p[3] == 6000f && !unk, "houseboat Sim: raw kept, shown point added");
        p = HouseboatCore.Points(4100f, 8210f, true, false, 0f, 0f, true, 5001f, 6001f, true, out unk);
        Check(p.Length == 4 && p[2] == 5001f && p[3] == 6001f && !unk, "display map failed: the hull stands in");
        p = HouseboatCore.Points(4100f, 8210f, true, false, 0f, 0f, false, 0f, 0f, true, out unk);
        Check(unk && p.Length == 2, "neither map nor hull: unknown (the caller counts a hit)");
        p = HouseboatCore.Points(4100f, 8210f, true, true, 5000f, 6000f, true, 0f, 0f, false, out unk);
        Check(p.Length == 2 && !unk, "ShownPos=0: raw only, as before");

        // HB-1 hull scope
        Check(!HouseboatCore.HullHousehold(Npc()), "NPC hull, nobody exempt on board: NPC");
        HouseboatCore.Hull h = Npc(); h.Known = false;
        Check(HouseboatCore.HullHousehold(h), "unreadable hull counts as household");
        h = Npc(); h.LotKnown = false;
        Check(HouseboatCore.HullHousehold(h), "hull without its lot counts as household");
        h = Npc(); h.ActiveNull = true;
        Check(HouseboatCore.HullHousehold(h), "no active household: household");
        h = Npc(); h.HouseholdNull = true;
        Check(HouseboatCore.HullHousehold(h), "vacant hull: household (scope unknown)");
        h = Npc(); h.HouseholdActive = true;
        Check(HouseboatCore.HullHousehold(h), "the active household's hull");
        h = Npc(); h.DriverExempt = true;
        Check(HouseboatCore.HullHousehold(h), "a household or selected driver");
        h = Npc(); h.OnBoardExempt = 1;
        Check(HouseboatCore.HullHousehold(h), "one household Sim on board");

        // HB-1 refusal
        Check(HouseboatCore.HullRefusal(false, true) == null && HouseboatCore.HullRefusal(false, false) == null, "outside the column: no refusal");
        Check(HouseboatCore.HullRefusal(true, true) == "household-boat-in-dropped-column", "household hull in the column refuses");
        string npc = HouseboatCore.HullRefusal(true, false);
        Check(npc != null && npc.StartsWith("boat-in-dropped-column"), "NPC hull in the column refuses too (no far boat model)");

        // slide check per Sim: a throw is unknown scope and refuses (pos-unknown), never skipped
        Check(HouseboatCore.SlideSim(false, false, false) == HouseboatCore.kUnknown, "position threw: unknown, not skipped");
        Check(HouseboatCore.SlideSim(false, true, true) == HouseboatCore.kUnknown, "position threw wins over other facts");
        Check(HouseboatCore.SlideSim(true, false, false) == HouseboatCore.kSkip, "outside the column: skipped");
        Check(HouseboatCore.SlideSim(true, false, true) == HouseboatCore.kInColumn, "NPC in the column: counted");
        Check(HouseboatCore.SlideSim(true, true, true) == HouseboatCore.kHouseholdIn, "household in the column");
        string sw = HouseboatCore.SlideSims(0, 1, null);
        Check(sw != null && sw.StartsWith("pos-unknown"), "one unreadable Sim refuses as pos-unknown");
        sw = HouseboatCore.SlideSims(2, 0, "x");
        Check(sw != null && sw.StartsWith("household-in-dropped-column: 2"), "household Sims refuse with the old reason text");
        Check(HouseboatCore.SlideSims(0, 0, null) == null, "nothing found: no refusal");

        // paging, boat position unknown: near only to lots by an anchor; no anchor refuses all
        Check(HouseboatCore.UnknownNear(null, 0f, 0f, 100f) && HouseboatCore.UnknownNear(new float[0], 5000f, 5000f, 100f), "no anchor: every lot near");
        float[] anchors = { 4500f, 6000f, 7000f, 5000f };
        Check(HouseboatCore.UnknownNear(anchors, 4550f, 6000f, 100f), "lot near the first anchor");
        Check(HouseboatCore.UnknownNear(anchors, 7000f, 5099f, 100f), "lot near the second anchor");
        Check(!HouseboatCore.UnknownNear(anchors, 5500f, 5500f, 100f), "lot far from every anchor: pageable again");
        Check(!HouseboatCore.UnknownNear(anchors, 4600f, 6000f, 100f), "exactly at the paging distance: not near (strict <, as Dist tests)");

        // HB-1 with HB-4 (FarDock): household and seen hulls refuse, unseen NPC hulls park
        bool park;
        Check(HouseboatCore.HullRefusalFar(true, false, false, false, out park).StartsWith("boat-in-dropped-column") && !park, "FarDock=0: NPC hull refuses as before");
        Check(HouseboatCore.HullRefusalFar(true, true, false, true, out park) == "household-boat-in-dropped-column" && !park, "FarDock=1: household hull refuses");
        Check(HouseboatCore.HullRefusalFar(true, false, true, true, out park) == "seen-boat-in-dropped-column" && !park, "FarDock=1: seen NPC hull refuses");
        Check(HouseboatCore.HullRefusalFar(true, false, false, true, out park) == null && park, "FarDock=1: unseen NPC hull parks");
        Check(HouseboatCore.HullRefusalFar(false, false, false, true, out park) == null && !park, "outside the column: nothing");

        // HB-4 unseen rule
        Check(HouseboatCore.Reach(100f, 10f) == 180f && HouseboatCore.Reach(20f, 10f) == 80f, "reach: max(80, 2 |dy|)");
        Check(!HouseboatCore.Seen(false, false, 500f, 500f, 80f, 500f), "far from everything: unseen");
        Check(HouseboatCore.Seen(true, false, 500f, 500f, 80f, 500f), "map view: seen");
        Check(HouseboatCore.Seen(false, true, 500f, 500f, 80f, 500f), "on screen: seen");
        Check(HouseboatCore.Seen(false, false, 90f, 500f, 80f, 500f), "camera target within reach plus hull radius: seen");
        Check(HouseboatCore.Seen(false, false, 500f, 90f, 80f, 500f), "camera position within reach plus hull radius: seen");
        Check(HouseboatCore.Seen(false, false, 500f, 500f, 80f, 90f), "household Sim within 80 m plus hull radius: seen");
        Check(!HouseboatCore.Seen(false, false, 97f, 97f, 80f, 97f), "just past reach plus radius: unseen");
        Check(HouseboatCore.Seen(false, false, float.NaN, 500f, 80f, 500f), "unreadable distance: seen");

        // HB-4 who leaves EA
        Check(HouseboatCore.FarGo(true, false, 1, true) == HouseboatCore.kStay, "household hull never leaves");
        Check(HouseboatCore.FarGo(false, true, 1, true) == HouseboatCore.kStay, "seen hull stays");
        Check(HouseboatCore.FarGo(false, false, 1, true) == HouseboatCore.kStopFirst, "sailing unseen NPC: stop EA's route first");
        Check(HouseboatCore.FarGo(false, false, 1, false) == HouseboatCore.kNoEstimate, "no EA estimate: no invented trip");
        Check(HouseboatCore.FarGo(false, false, 0, false) == HouseboatCore.kParkNow && HouseboatCore.FarGo(false, false, 2, false) == HouseboatCore.kParkNow, "stationary or docked: park now");
        Check(HouseboatCore.FarGo(false, false, 7, true) == HouseboatCore.kStay, "unknown status: stays with EA");

        // HB-4 trip time and place
        Check(HouseboatCore.Arrival(1000, 600f, 300f, 150f) == 1300, "half the route ahead: half EA's estimate");
        Check(HouseboatCore.Arrival(1000, 600f, 300f, 600f) == 1600, "remaining past the length clamps to the whole estimate");
        Check(HouseboatCore.Arrival(1000, 0f, 300f, 150f) == 1000 && HouseboatCore.Arrival(1000, float.NaN, 300f, 150f) == 1000, "no estimate: no trip time");
        float[] path = { 0f, 0f, 100f, 0f, 100f, 100f };
        Check(HouseboatCore.PathLength(path) == 200f, "path length");
        float x, z;
        HouseboatCore.At(path, 1000, 1200, 900, out x, out z);
        Check(x == 0f && z == 0f, "before departure: at the start");
        HouseboatCore.At(path, 1000, 1200, 1050, out x, out z);
        Check(Math.Abs(x - 50f) < 0.01f && z == 0f, "a quarter of the time: half the first leg");
        HouseboatCore.At(path, 1000, 1200, 1150, out x, out z);
        Check(x == 100f && Math.Abs(z - 50f) < 0.01f, "three quarters: half the second leg");
        HouseboatCore.At(path, 1000, 1200, 5000, out x, out z);
        Check(x == 100f && z == 100f, "after arrival: at the end");
        HouseboatCore.At(new float[] { 7f, 8f }, 0, 0, 50, out x, out z);
        Check(x == 7f && z == 8f, "a one-point trip holds its point");
        HouseboatCore.At(null, 0, 10, 5, out x, out z);
        Check(float.IsNaN(x), "no path: no point");
        Check(HouseboatCore.WakePlace(true, true, true, false) == HouseboatCore.kWakeDockDest, "arrived with a destination: dock there");
        Check(HouseboatCore.WakePlace(true, true, true, true) == HouseboatCore.kWakeDockDest, "arrived, live point: still docks at the destination");
        Check(HouseboatCore.WakePlace(false, true, true, true) == HouseboatCore.kWakeAtPoint, "mid-trip, live point: at the point");
        Check(HouseboatCore.WakePlace(false, true, true, false) == HouseboatCore.kWakeDockDest, "point not live: destination dock");
        Check(HouseboatCore.WakePlace(false, false, true, false) == HouseboatCore.kWakeDockOrigin, "no destination: origin dock");
        Check(HouseboatCore.WakePlace(false, false, false, false) == HouseboatCore.kWakeNot, "nowhere: stays parked");

        // HB-4 resume after a mid-trip wake
        Check(HouseboatCore.Resume(true, false, false, true, false) == HouseboatCore.kResumeDone, "docked: resumed trip done");
        Check(HouseboatCore.Resume(false, true, false, true, true) == HouseboatCore.kResumeWait && HouseboatCore.Resume(false, false, true, false, true) == HouseboatCore.kResumeWait, "EA still sailing: wait");
        Check(HouseboatCore.Resume(false, false, false, false, true) == HouseboatCore.kResumeDockNearest, "EA refused, unseen, free gangway: dock nearest");
        Check(HouseboatCore.Resume(false, false, false, true, true) == HouseboatCore.kResumeLeave, "EA refused while seen: left at sea, never a seen teleport");
        Check(HouseboatCore.Resume(false, false, false, false, false) == HouseboatCore.kResumeLeave, "EA refused, no free gangway: left");

        // HB-4 sidecar line
        HouseboatCore.Trip trip = new HouseboatCore.Trip();
        trip.Hull = 0x00ab00cd00ef0012UL; trip.Origin = 5; trip.Dest = 0xffffffffffffffffUL; trip.Depart = 123456789; trip.Arrive = 123460000;
        trip.SavedX = 4100.25f; trip.SavedZ = 6123.5f; trip.Path = new float[] { 4100.25f, 6123.5f, 4200.125f, 6200f };
        HouseboatCore.Trip back;
        Check(HouseboatCore.Parse(HouseboatCore.Line(trip), out back) && back.Hull == trip.Hull && back.Origin == 5 && back.Dest == trip.Dest
              && back.Depart == trip.Depart && back.Arrive == trip.Arrive && back.SavedX == trip.SavedX && back.SavedZ == trip.SavedZ
              && back.Path.Length == 4 && back.Path[2] == 4200.125f && back.Path[3] == 6200f, "sidecar line round trip");
        Check(!HouseboatCore.Parse("boat 1 2 3 4", out back), "short line refused");
        Check(!HouseboatCore.Parse(HouseboatCore.Line(trip) + " 1", out back), "odd path refused");
        Check(!HouseboatCore.Parse(HouseboatCore.Line(trip).Replace("boat ", "ship "), out back), "wrong tag refused");
        HouseboatCore.Trip bad = trip; bad.Arrive = trip.Depart - 1;
        Check(!HouseboatCore.Parse(HouseboatCore.Line(bad), out back), "arrival before departure refused");
        bad = trip; bad.Path = new float[] { 1f, float.NaN };
        Check(!HouseboatCore.Parse(HouseboatCore.Line(bad), out back), "NaN path refused");
        Check(HouseboatCore.TripMatches(trip, trip.Hull, 4100.5f, 6123.5f), "hull where the save put it: the trip applies");
        Check(!HouseboatCore.TripMatches(trip, trip.Hull, 4102f, 6123.5f), "hull moved since: stale");
        Check(!HouseboatCore.TripMatches(trip, trip.Hull + 1, 4100.25f, 6123.5f), "another hull: stale");

        // HB-2 strip
        float[] box;
        Check(HouseboatCore.Strip(0f, 2048f, 2048f, 2048f, 4096f, out box) == "ok", "vanilla Isla Paradiso: strip fits the 4096 root exactly");
        Check(box[0] == 8f && box[1] == 2048f && box[2] == 2056f && box[3] == 4096f, "strip box x [8, 2048) z [2056, 4096)");
        Check(HouseboatCore.Strip(0f, 8192f, 8192f, 2048f, 8192f, out box) == "strip-outside-physics-root", "8192 world with an 8192 root: refused (G-672)");
        Check(HouseboatCore.Strip(0f, 8192f, 8192f, 2048f, 16384f, out box) == "ok", "8192 world with PhysicsRootM=16384: ok");
        Check(box[2] == 8200f && box[3] == 10240f, "8192 strip z [8200, 10240)");
        Check(HouseboatCore.Strip(0f, 4096f, 4096f, 2048f, 4096f, out box) == "strip-outside-physics-root", "4096 world, stock root: refused");
        Check(HouseboatCore.Strip(0f, 8192f, 1024f, 2048f, 4096f, out box) == "strip-outside-physics-root", "x past the root refuses");
        Check(HouseboatCore.Strip(0f, 2048f, 2048f, 0f, 4096f, out box) == "none", "depth 0 (no EP10): none");
        Check(HouseboatCore.Strip(float.NaN, 2048f, 2048f, 2048f, 4096f, out box) == "strip-unreadable", "NaN min x: unreadable");
        Check(HouseboatCore.Strip(0f, 2048f, 2048f, 2048f, float.NaN, out box) == "strip-unreadable", "NaN root: unreadable");
        Check(HouseboatCore.Strip(0f, 2048f, 2048f, 2048f, 0f, out box) == "strip-unreadable", "zero root: unreadable");
        Check(HouseboatCore.Strip(100f, 50f, 2048f, 2048f, 4096f, out box) == "strip-unreadable", "max x below min x: unreadable");

        Console.WriteLine("houseboat selftest: " + (sFails == 0 ? "PASS" : "FAIL") + " (" + sChecks + " checks, " + sFails + " failed)");
        return sFails == 0 ? 0 : 1;
    }
}
