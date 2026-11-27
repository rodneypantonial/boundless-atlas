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
