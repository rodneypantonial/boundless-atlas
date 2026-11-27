using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;

using Sims3.Gameplay.Actors;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Objects.Island;
using Sims3.SimIFace;

namespace Atlas
{
    // internal calls of native/atlas/houseboat.cpp (group 14); never called before AtlasNative.Has(kHouseboat)
    public static class HouseboatNative
    {
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Switch(string name);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Log(string line);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern float Strip(int i);
        // HB-4 FarDock sidecar (houseboat.cpp, native 2): Len -1 no file, -2 error; Write / Delete 0 = ok
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int TripLen(string key);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int TripChar(int i);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int TripWrite(string key, string text);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int TripDelete(string key);
    }

    // Houseboat guards (docs/057 §6), rules in HouseboatCore.cs:
    //   HB-0 ShownPos (default 1): household position tests see a Sim on a houseboat at its strip point and at the boat.
    //   HB-1 HullGuard (default 1): a slide refuses while a hull is in the dropped column (household hull by scope; with
    //        FarDock=0 any hull, with FarDock=1 household / unknown-scope and seen NPC hulls, unseen NPC hulls park).
    //   HB-2 StripCheck (default 0): at world load, one line with the strip box, the houseboat lot count and the physics
    //        root; Strip() answers the verdict for later houseboat features (none of them weakens HB-0 / HB-1).
    //   HB-4 FarDock (default 0): far boat trips (FarDock.cs).
    // Both guards only refuse more than before, so they stay on without atlas.asi (Has(14) false = the defaults).
    public static class HouseboatGuard
    {
        public const string kVersion = "0.1.0-hb1";

        // ini values do not change in a session: read once the group is registered; until then -1 (the defaults)
        static int[] sSw;
        static int Sw(int i)
        {
            if (sSw != null) return sSw[i];
            try
            {
                if (!AtlasNative.Has(AtlasNative.kHouseboat)) return -1;
                sSw = new int[] { HouseboatNative.Switch("ShownPos"), HouseboatNative.Switch("HullGuard"), HouseboatNative.Switch("StripCheck"), HouseboatNative.Switch("FarDock") };
                return sSw[i];
            }
            catch (Exception) { return -1; }
        }
        public static bool ShownOn { get { return HouseboatCore.On(Sw(0), true); } }
        public static bool HullOn { get { return HouseboatCore.On(Sw(1), true); } }
        public static bool StripOn { get { return HouseboatCore.On(Sw(2), false); } }
        // HB-4 needs the native sidecar calls (native 2): an older atlas.asi answers -1 for FarDock, which keeps it off
        public static bool FarOn { get { return HouseboatCore.On(Sw(3), false); } }

        public delegate bool PointTest(float x, float z);

        // HB-0: true when any point of the Sim passes test; an unreadable Sim, or one on a houseboat whose boat cannot
        // be placed, counts as a hit (unknown counts as household)
        public static bool Any(Sim s, PointTest test)
        {
            float[] p;
            try { p = PointsOf(s); } catch (Exception) { return true; }
            if (p == null) return true;
            for (int i = 0; i + 1 < p.Length; i += 2) if (test(p[i], p[i + 1])) return true;
            return false;
        }

        // the raw point, plus the shown point for a Sim on a houseboat lot; null = unknown
        public static float[] PointsOf(Sim s)
        {
            Vector3 raw = s.Position;
            Lot lot = s.LotCurrent;
            bool onHb = lot != null && lot.IsHouseboatLot();
            bool mapped = false, hullKnown = false;
            Vector3 shown = Vector3.Zero, hull = Vector3.Zero;
            if (onHb && ShownOn)
            {
                try { mapped = World.GetWorldToHouseboatDisplayPosition(lot.LotId, raw, out shown); } catch (Exception) { mapped = false; }
                if (!mapped)
                {
                    try { Houseboat hb = lot.GetHouseboat(); if (hb != null && !hb.HasBeenDestroyed) { hull = hb.Position; hullKnown = true; } } catch (Exception) { hullKnown = false; }
                }
            }
            bool unknown;
            float[] p = HouseboatCore.Points(raw.x, raw.z, onHb, mapped, shown.x, shown.z, hullKnown, hull.x, hull.z, ShownOn, out unknown);
            if (onHb && !unknown && p.Length >= 4) sLastBoat[lot.LotId] = new float[] { p[2], p[3] };   // anchor for a later unknown
            return unknown ? null : p;
        }

        // HB-0 for distance tests: nearer than far to the lot from any point. A Sim on a houseboat whose boat cannot be
        // placed is near only to lots within far of an anchor (HouseboatCore.UnknownNear); no anchor = near to every lot.
        public static bool Near(Sim s, Lot lot, float far)
        {
            float[] p; Vector3 c;
            try { p = PointsOf(s); c = lot.Position; } catch (Exception) { sPosUnknown++; return true; }
            if (p == null)
            {
                sUnknownNear++;
                float[] a = Anchors(s);
                if (!sUnknownLogged)
                {
                    sUnknownLogged = true;
                    Say("atlas:houseboat paging: a household Sim on houseboat lot 0x" + SafeLotId(s) + " has no boat position (no display map, no hull); "
                        + (a == null ? "no anchor: every candidate refused" : (a.Length / 2) + " anchors (last boat point, gangways of its hull): candidates within the paging distance refused")
                        + " (logged once per session; counter hbUnknownNear)");
                }
                return HouseboatCore.UnknownNear(a, c.x, c.z, far);
            }
            for (int i = 0; i + 1 < p.Length; i += 2)
            {
                float dx = p[i] - c.x, dz = p[i + 1] - c.z;
                if (Math.Sqrt(dx * dx + dz * dz) < far) return true;
            }
            return false;
        }

        // session state, dropped at world quit (no leaks): last boat point per houseboat lot, counters
        static readonly Dictionary<ulong, float[]> sLastBoat = new Dictionary<ulong, float[]>();
        static int sPosUnknown, sUnknownNear;
        static bool sUnknownLogged;
        public static void CountPosUnknown() { sPosUnknown++; }
        // the load-finished step ran in this world (docs/052 §4.1: the StartWatch fallback runs it only when not); per
        // world lot, so a world after a cut quit and a cut load start still runs it
        static readonly ReadyCore.OncePerWorld sLoaded = new ReadyCore.OncePerWorld();
        static object WorldToken() { try { return LotManager.GetWorldLot(); } catch (Exception) { return null; } }
        public static bool Loaded { get { return sLoaded.Ran(WorldToken()); } }
        public static void LoadStarted() { sLoaded.Clear(); }
        public static void WorldQuit()
        {
            sLoaded.Clear();
            Say("atlas:houseboat world quit: last boat points " + sLastBoat.Count + ", hbPosUnknown " + sPosUnknown + ", hbUnknownNear " + sUnknownNear);
            sLastBoat.Clear(); sPosUnknown = 0; sUnknownNear = 0;
            FarDock.WorldQuit();
        }

        static string SafeLotId(Sim s) { try { return s.LotCurrent.LotId.ToString("X16"); } catch (Exception) { return "?"; } }

        // anchors of a Sim on a houseboat lot whose boat cannot be placed; null = none (refuse all)
        static float[] Anchors(Sim s)
        {
            try
            {
                Lot lot = s.LotCurrent;
                if (lot == null) return null;
                List<float> a = new List<float>();
                float[] last;
                if (sLastBoat.TryGetValue(lot.LotId, out last)) { a.Add(last[0]); a.Add(last[1]); }
                ObjectGuid parent = World.GetHouseboatParent(lot.LotId);
                if (parent != ObjectGuid.InvalidObjectGuid)
                    foreach (Gangway g in Sims3.Gameplay.Queries.GetObjects<Gangway>())
                        if (g != null && !g.HasBeenDestroyed && g.HouseboatId == parent) { Vector3 v = g.Position; a.Add(v.x); a.Add(v.z); }
                return a.Count >= 2 ? a.ToArray() : null;
            }
            catch (Exception) { return null; }
        }

        // HB-0 for viewer lists: the extra shown points of a Sim (empty when none)
        public static void AddShown(Sim s, List<Vector3> into)
        {
            try
            {
                float[] p = PointsOf(s);
                if (p == null) return;
                for (int i = 2; i + 1 < p.Length; i += 2) into.Add(new Vector3(p[i], 0f, p[i + 1]));
            }
            catch (Exception) { }
        }

        // HB-0 for lot exemptions: the lot under the hull and its port lot, for a Sim on a houseboat
        public static void HullLots(Sim s, List<Lot> into)
        {
            try
            {
                if (!ShownOn) return;
                Lot lot = s.LotCurrent;
                if (lot == null || !lot.IsHouseboatLot()) return;
                Houseboat hb = lot.GetHouseboat();
                if (hb == null || hb.HasBeenDestroyed) return;
                if (hb.LotCurrent != null) into.Add(hb.LotCurrent);
                Lot port = hb.GetPortLot();
                if (port != null) into.Add(port);
            }
            catch (Exception) { }
        }

        // HB-1: the hull's scope (HouseboatCore.HullHousehold over Scope.HouseholdExempt)
        public static bool HullHousehold(Houseboat hb)
        {
            HouseboatCore.Hull h = new HouseboatCore.Hull();
            try
            {
                if (hb == null || hb.HasBeenDestroyed) return true;
                Lot lot = hb.GetHouseboatLot();
                h.LotKnown = lot != null;
                Sims3.Gameplay.CAS.Household act = Sims3.Gameplay.CAS.Household.ActiveHousehold;
                h.ActiveNull = act == null;
                if (lot != null)
                {
                    h.HouseholdNull = lot.Household == null;
                    h.HouseholdActive = lot.Household != null && lot.Household == act;
                    foreach (Sim s in lot.GetSims()) if (Scope.HouseholdExempt(s)) h.OnBoardExempt++;
                }
                Sim d = hb.GetDriver();
                h.DriverExempt = d != null && Scope.HouseholdExempt(d);
                h.Known = true;
            }
            catch (Exception) { h.Known = false; }
            return HouseboatCore.HullHousehold(h);
        }

        // HB-1: the first refusal of any hull whose position passes dropped; null when none (or HullGuard=0)
        public static string HullRefusal(PointTest dropped, out int hulls, out int inColumn)
        {
            hulls = 0; inColumn = 0;
            if (!HullOn) return null;
            string first = null;
            Houseboat[] all;
            try { all = Sims3.Gameplay.Queries.GetObjects<Houseboat>(); } catch (Exception) { return "boat-list-unreadable (unknown scope)"; }
            foreach (Houseboat hb in all)
            {
                if (hb == null) continue;
                hulls++;
                bool d;
                try { Vector3 p = hb.Position; d = dropped(p.x, p.z); } catch (Exception) { d = true; }
                if (!d) continue;
                inColumn++;
                bool hh = HullHousehold(hb), park;
                string why = HouseboatCore.HullRefusalFar(true, hh, !hh && FarOn && FarDock.Seen(hb), FarOn, out park);
                if (park) why = FarDock.ParkForSlide(hb);   // null = parked, else why it could not leave EA yet
                if (why == null) { inColumn--; continue; }
                if (first == null || why.StartsWith("household")) first = why + " (0x" + hb.ObjectId.Value.ToString("X16") + ")";
            }
            return first;
        }

        // HB-2: verdict of the strip against the physics root; "off" with StripCheck=0
        public static string Strip(out float[] box)
        {
            box = null;
            if (!StripOn) return "off";
            if (!AtlasNative.Has(AtlasNative.kHouseboat)) return "strip-unreadable (" + AtlasNative.Missing(AtlasNative.kHouseboat) + ")";
            float[] v = new float[5];
            try { for (int i = 0; i < 5; i++) v[i] = HouseboatNative.Strip(i); } catch (Exception) { return "strip-unreadable"; }
            return HouseboatCore.Strip(v[0], v[1], v[2], v[3], v[4], out box) + ", root " + v[4];
        }

        // world load finished: the HB-2 line (StripCheck=1 only) and the switch line
        public static void OnLoadFinished()
        {
            object world = WorldToken();
            if (sLoaded.Ran(world)) return;  // once per world: the handler, or the fallback when the handler was cut
            sLoaded.Mark(world);
            try
            {
                string line = "atlas:houseboat " + kVersion + " ShownPos=" + (ShownOn ? 1 : 0) + " HullGuard=" + (HullOn ? 1 : 0) + " StripCheck=" + (StripOn ? 1 : 0) + " FarDock=" + (FarOn ? 1 : 0)
                    + (AtlasNative.Has(AtlasNative.kHouseboat) ? "" : " (defaults: " + AtlasNative.Missing(AtlasNative.kHouseboat) + ")");
                if (StripOn)
                {
                    float[] box;
                    string v = Strip(out box);
                    int lots = 0;
                    foreach (Lot l in LotManager.AllLots) if (l != null && l.IsHouseboatLot()) lots++;
                    line += "; strip " + v + (box != null ? " box x [" + box[0] + ", " + box[1] + ") z [" + box[2] + ", " + box[3] + ")" : "") + ", houseboat lots " + lots;
                }
                Say(line);
                FarDock.OnLoadFinished();
            }
            catch (Exception) { }
        }

        static void Say(string line)
        {
            try { if (AtlasNative.Has(AtlasNative.kHouseboat)) { HouseboatNative.Log(line); return; } } catch (Exception) { }
            AtlasNative.Say(line);
        }
    }
}
