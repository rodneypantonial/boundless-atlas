using System;

namespace Atlas
{
    // Pure rules of the houseboat guards (docs/057 §6 HB-0..HB-2), no game types: tools/selftest/houseboat checks them.
    //
    // HB-0 ShownPos: a Sim on a houseboat stands in EA's strip past the far z edge (0xC6ACB0); the boat shows at the hull.
    // A household test must look at both: the raw point (kept, so the guard never refuses less than before) and the shown
    // point (EA's display map, else the hull). HB-1 HullGuard: the hull is household scope when its lot's household is the
    // active one, its driver or anyone on board is, or anything is unknown. HB-2 StripCheck: the strip box from WM and
    // whether the physics root holds it (docs/057 §3).
    public static class HouseboatCore
    {
        public const float kSlotInset = 8f;  // 0xC6ACB0: slots start 8 m inside x and 8 m past the far z edge

        // a switch read back from atlas.ini; < 0 = not known (no atlas.asi or group not registered): the default.
        // Guards that only refuse more (ShownPos, HullGuard) default to 1.
        public static bool On(int value, bool defaultOn) { return value < 0 ? defaultOn : value != 0; }

        // HB-0: the points a household test must check for one Sim, as x, z pairs. raw always; on a houseboat lot also the
        // shown point (mapped), else the hull. unknown = on a houseboat lot with neither: the caller treats it as a hit.
        public static float[] Points(float rx, float rz, bool onHouseboatLot, bool mapped, float sx, float sz,
                                     bool hullKnown, float hx, float hz, bool shownOn, out bool unknown)
        {
            unknown = false;
            if (!shownOn || !onHouseboatLot) return new float[] { rx, rz };
            if (mapped) return new float[] { rx, rz, sx, sz };
            if (hullKnown) return new float[] { rx, rz, hx, hz };
            unknown = true;
            return new float[] { rx, rz };
        }

        // HB-1: facts about one hull, read by the game half (any throw there = Known false)
        public struct Hull
        {
            public bool Known;            // hull and its lot read without a throw
            public bool LotKnown;         // the houseboat lot exists
            public bool HouseholdNull;    // no household on the lot (vacant)
            public bool ActiveNull;       // no active household
            public bool HouseholdActive;  // the lot's household is the active one
            public bool DriverExempt;     // a driver and Scope.HouseholdExempt says yes
            public int OnBoardExempt;     // Sims on the lot that Scope.HouseholdExempt names
        }

        // unknown scope counts as household; a vacant hull too (nobody can say it is NPC)
        public static bool HullHousehold(Hull h)
        {
            if (!h.Known || !h.LotKnown || h.ActiveNull || h.HouseholdNull) return true;
            if (h.HouseholdActive || h.DriverExempt) return true;
            return h.OnBoardExempt > 0;
        }

        // HB-1 slide refusal for one hull; null = no refusal. NPC hulls refuse too until a far boat model exists (HB-4):
        // a dropped hull would leave its pinned lot with no display (0xAB33F0 falls back to identity).
        public static string HullRefusal(bool dropped, bool household)
        {
            if (!dropped) return null;
            return household ? "household-boat-in-dropped-column" : "boat-in-dropped-column (no far boat model yet, docs/057 HB-4)";
        }

        // Slide check, one Sim (Rebase.cs SlideRefusal, HhWatch): readOk false = its position threw. Unknown counts as
        // household, so a throw is never skipped: kUnknown refuses the slide as pos-unknown.
        public const int kSkip = 0, kInColumn = 1, kHouseholdIn = 2, kUnknown = 3;
        public static int SlideSim(bool readOk, bool household, bool dropped)
        {
            if (!readOk) return kUnknown;
            if (!dropped) return kSkip;
            return household ? kHouseholdIn : kInColumn;
        }

        // the slide check's verdict over its counts; null = no refusal from Sims
        public static string SlideSims(int householdIn, int posUnknown, string first)
        {
            if (posUnknown > 0) return "pos-unknown: " + posUnknown + " Sims whose position could not be read (unknown scope counts as household)";
            if (householdIn > 0) return "household-in-dropped-column: " + householdIn + " household, selected or unknown-scope Sims, first " + first;
            return null;
        }

        // Paging, a household Sim on a houseboat whose boat cannot be placed (no display map, no hull): the candidate lot
        // counts as near when it lies within far of any anchor (the last known boat point, a gangway that names the lot's
        // parent hull). No anchor: every candidate is near (refuse all, as before).
        public static bool UnknownNear(float[] anchors, float lotX, float lotZ, float far)
        {
            if (anchors == null || anchors.Length < 2) return true;
            for (int i = 0; i + 1 < anchors.Length; i += 2)
            {
                float dx = anchors[i] - lotX, dz = anchors[i + 1] - lotZ;
                if (Math.Sqrt(dx * dx + dz * dz) < far) return true;
            }
            return false;
        }

        // HB-2: strip box [x0, x1) x [z0, z1) and the verdict. root = physics loose-tree root (0xFEFBCC, maybe patched).
        // "ok", "none" (no strip: depth 0, no houseboats can exist), or a refusal reason.
        public static string Strip(float minX, float maxX, float maxZ, float depth, float root, out float[] box)
        {
            box = new float[] { minX + kSlotInset, maxX, maxZ + kSlotInset, maxZ + depth };
            if (float.IsNaN(minX) || float.IsNaN(maxX) || float.IsNaN(maxZ) || float.IsNaN(depth) || float.IsNaN(root)) return "strip-unreadable";
            if (depth <= 0f) return "none";
            if (maxX <= minX || maxZ <= 0f) return "strip-unreadable";
            if (root <= 0f) return "strip-unreadable";
            if (maxZ + depth > root || maxX > root) return "strip-outside-physics-root";
            return "ok";
        }
    }
}
