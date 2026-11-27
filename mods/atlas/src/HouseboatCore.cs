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

        // HB-1 with HB-4 (FarDock=1): only household / unknown-scope hulls and seen NPC hulls refuse; an unseen NPC hull in
        // the dropped column goes to the far state machine (park = true) instead. FarDock=0: HullRefusal above, unchanged.
        public static string HullRefusalFar(bool dropped, bool household, bool seen, bool farOn, out bool park)
        {
            park = false;
            if (!farOn) return HullRefusal(dropped, household);
            if (!dropped) return null;
            if (household) return "household-boat-in-dropped-column";
            if (seen) return "seen-boat-in-dropped-column";
            park = true;
            return null;
        }

        // ---- HB-4 far boat (docs/057 §6.2): an unseen NPC hull leaves EA as a deterministic trip ----

        // The project's unseen rule at a point (as ts3fixes FarCompute plus EA's on-screen byte): seen in map view, on
        // screen, within reach of the camera target or position (reach = max(80, 2 |camera y - target y|)), or within 80 m
        // of a household Sim. Distances are to the hull centre less its radius, so a long hull counts as seen early.
        public const float kViewerM = 80f, kHullRadiusM = 16f;
        public static float Reach(float camY, float targetY) { return Math.Max(kViewerM, 2f * Math.Abs(camY - targetY)); }
        public static bool Seen(bool mapView, bool onScreen, float dTarget, float dCam, float reach, float dHousehold)
        {
            if (mapView || onScreen) return true;
            if (float.IsNaN(dTarget) || float.IsNaN(dCam) || float.IsNaN(dHousehold) || float.IsNaN(reach)) return true;   // unreadable = seen
            return dTarget - kHullRadiusM < reach || dCam - kHullRadiusM < reach || dHousehold - kHullRadiusM < kViewerM;
        }

        // Whether a hull may leave EA now. status: EA's Houseboat.Status (0 StationaryAtSea, 1 Routing, 2 Docked).
        public const int kStay = 0, kParkNow = 1, kStopFirst = 2, kNoEstimate = 3;
        public static int FarGo(bool household, bool seen, int status, bool estimateOk)
        {
            if (household || seen) return kStay;
            if (status == 1) return estimateOk ? kStopFirst : kNoEstimate;   // a trip needs EA's own travel estimate
            if (status == 0 || status == 2) return kParkNow;
            return kStay;                                                    // unknown status: leave it to EA
        }

        // A trip: path = x,z pairs from the hull's point along EA's planned route (one pair = no trip), departing at depart
        // and arriving at arrive (sim ticks). EA's estimate (Route.GetEstimatedTravelTime, ticks) over the whole route
        // scales by the part still ahead.
        public static long Arrival(long depart, float estimateTicks, float routeLen, float remaining)
        {
            if (!(estimateTicks > 0f) || !(routeLen > 0f) || remaining <= 0f) return depart;
            double f = Math.Min(1.0, remaining / routeLen);
            return depart + (long)Math.Ceiling(estimateTicks * f);
        }

        public static float PathLength(float[] path)
        {
            double s = 0;
            if (path != null) for (int i = 2; i + 1 < path.Length; i += 2) { double dx = path[i] - path[i - 2], dz = path[i + 1] - path[i - 1]; s += Math.Sqrt(dx * dx + dz * dz); }
            return (float)s;
        }

        // the computed point at now: a constant speed along the path, held at the start before depart, at the end after arrive
        public static void At(float[] path, long depart, long arrive, long now, out float x, out float z)
        {
            x = float.NaN; z = float.NaN;
            if (path == null || path.Length < 2) return;
            x = path[0]; z = path[1];
            if (path.Length < 4 || arrive <= depart || now <= depart) return;
            int last = path.Length - 2;
            if (now >= arrive) { x = path[last]; z = path[last + 1]; return; }
            double want = PathLength(path) * (double)(now - depart) / (arrive - depart);
            for (int i = 2; i + 1 < path.Length; i += 2)
            {
                double dx = path[i] - path[i - 2], dz = path[i + 1] - path[i - 1], seg = Math.Sqrt(dx * dx + dz * dz);
                if (want <= seg && seg > 0)
                {
                    double f = want / seg;
                    x = (float)(path[i - 2] + dx * f); z = (float)(path[i - 1] + dz * f);
                    return;
                }
                want -= seg;
            }
            x = path[last]; z = path[last + 1];
        }

        // Where a parked hull comes back. arrived + a destination gangway: EA's docking steps there. Else the computed point
        // when it is live (in the window) or the caller woke it because a viewer is near. Else (only ever unseen, e.g. at a
        // save) the destination gangway, then the origin gangway; none of them = stay parked.
        public const int kWakeAtPoint = 0, kWakeDockDest = 1, kWakeDockOrigin = 2, kWakeNot = 3;
        public static int WakePlace(bool arrived, bool hasDest, bool hasOrigin, bool pointLive)
        {
            if (arrived && hasDest) return kWakeDockDest;
            if (pointLive) return kWakeAtPoint;
            if (hasDest) return kWakeDockDest;
            if (hasOrigin) return kWakeDockOrigin;
            return kWakeNot;
        }

        // A hull woken mid-trip resumes by EA's own sail (port set to the destination as Helm.MoveToPort does, then
        // Houseboat.RequestAutopilotReturnToPort, EA's ReturnToPort with no driver). Each tick after the request:
        // docked = done; still autopiloting or routing = wait; EA gave up (refused) = dock at the nearest free gangway while
        // unseen, else leave it at sea and log it.
        public const int kResumeWait = 0, kResumeDone = 1, kResumeDockNearest = 2, kResumeLeave = 3;
        public static int Resume(bool docked, bool autopiloting, bool routing, bool seen, bool nearestFree)
        {
            if (docked) return kResumeDone;
            if (autopiloting || routing) return kResumeWait;
            return !seen && nearestFree ? kResumeDockNearest : kResumeLeave;
        }

        // Sidecar line (never in the .sims3): hull guid, origin gangway, destination gangway, depart, arrive, the point the
        // hull was put at for the save (x, z), then the path pairs. All hex / invariant numbers, space separated.
        public struct Trip { public ulong Hull, Origin, Dest; public long Depart, Arrive; public float SavedX, SavedZ; public float[] Path; }
        public static string Line(Trip t)
        {
            System.Text.StringBuilder b = new System.Text.StringBuilder();
            b.Append("boat ").Append(t.Hull.ToString("x16")).Append(' ').Append(t.Origin.ToString("x16")).Append(' ').Append(t.Dest.ToString("x16"))
             .Append(' ').Append(t.Depart).Append(' ').Append(t.Arrive)
             .Append(' ').Append(t.SavedX.ToString("R", System.Globalization.CultureInfo.InvariantCulture))
             .Append(' ').Append(t.SavedZ.ToString("R", System.Globalization.CultureInfo.InvariantCulture));
            if (t.Path != null) foreach (float f in t.Path) b.Append(' ').Append(f.ToString("R", System.Globalization.CultureInfo.InvariantCulture));
            return b.ToString();
        }
        public static bool Parse(string line, out Trip t)
        {
            t = new Trip();
            if (line == null) return false;
            string[] p = line.Trim().Split(' ');
            if (p.Length < 10 || p[0] != "boat" || (p.Length - 8) % 2 != 0) return false;
            System.Globalization.CultureInfo inv = System.Globalization.CultureInfo.InvariantCulture;
            System.Globalization.NumberStyles hex = System.Globalization.NumberStyles.HexNumber, flt = System.Globalization.NumberStyles.Float;
            if (!ulong.TryParse(p[1], hex, inv, out t.Hull) || !ulong.TryParse(p[2], hex, inv, out t.Origin) || !ulong.TryParse(p[3], hex, inv, out t.Dest)) return false;
            if (!long.TryParse(p[4], System.Globalization.NumberStyles.Integer, inv, out t.Depart) || !long.TryParse(p[5], System.Globalization.NumberStyles.Integer, inv, out t.Arrive)) return false;
            if (!float.TryParse(p[6], flt, inv, out t.SavedX) || !float.TryParse(p[7], flt, inv, out t.SavedZ)) return false;
            t.Path = new float[p.Length - 8];
            for (int i = 0; i < t.Path.Length; i++) if (!float.TryParse(p[8 + i], flt, inv, out t.Path[i]) || float.IsNaN(t.Path[i]) || float.IsInfinity(t.Path[i])) return false;
            return t.Hull != 0 && t.Arrive >= t.Depart && !float.IsNaN(t.SavedX) && !float.IsNaN(t.SavedZ);
        }

        // A sidecar trip applies at load only to the hull it names and only when that hull loaded where the trip put it for
        // the save (within 1 m): another save of the same game shares the file, and a hull moved since is not this trip's.
        public static bool TripMatches(Trip t, ulong hull, float x, float z)
        {
            if (t.Hull != hull) return false;
            float dx = x - t.SavedX, dz = z - t.SavedZ;
            return dx * dx + dz * dz <= 1f;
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
