// Progressive fog, crossing gate and prefetch, script half (docs/022 §8.8.29 item 5, handoff slide-speedups-1204 steps 4,
// 5, 6 and 7c; pure part FogCore.cs, native half native/atlas/rings.cpp). Idle unless atlas.asi runs with
// [Rings] FogStages=1, CrossGate=1 or Prefetch=1 (all default 0); RingsTask calls Update every pager update (30 ticks).
//
// Pending content (what a cloud stands for): a born lot still empty (Born, the one in flight included), the P1 dropped
// lot, and a 2048 m tile whose terrain a producer marked pending (AtlasFogMarkTile / Fog.Mark: the R-9 strip build,
// tile-local load). Stages per tile: general -> terrain -> lot-ready (FogCore). The imposter of a pending lot shows under
// its cloud until the lot loads.
//
// Crossing gate (CrossGate=1): SimRoutingComponent.DoRoute and CarRoutingComponent.DoRoute are swapped (FreezeSwap, before
// the game compiles them; ts3fixes BlockedUse swaps the first one too, the swaps chain). A route whose end lies on a
// pending lot the Sim is not on, or in a terrain-pending tile the Sim is not in, waits before it starts: the Sim stands
// where it is (never moved, never teleported by us). Routing targets, autonomy targets and travel all end in such a
// route. Household, selected and unknown-scope Sims: the lot jumps the load queue at once, is hurried (top priority)
// after 10 s, and the route goes as in vanilla after 30 s; never failed by us. NPCs: the lot jumps the queue; after 60 s
// their route fails through EA's own exit reason and they replan. A save, travel, cancel or reset ends a hold at once.
// The whole path is checked (samples every 4 m, FogCore.FirstBlocked): the first pending tile or lot on the way holds the
// route; a Sim (not a vehicle) first walks its own way to 3 m before it, then waits, then its route is replanned from
// there. Cars, boats (BoatRoutingComponent) and houseboats (Houseboat.DoRoute) are gated like cars: the driver waits
// where the vehicle stands. The chain on SimRoutingComponent.DoRoute with ts3fixes BlockedUse (either swap order chains)
// is read back from the MonoMethod structs at the first update and on change ("atlas:fog gate chain: ...").
//
// Prefetch (Prefetch=1): pending terrain tiles first (the nearest is offered to the producer, AtlasFogNextTerrain), then
// the nearest pending born lots within 3 x FarM of the camera or a household Sim, paged in by Born.Tick as speculative
// work (live, unpaused, no rebase, not held by the map view). Hits: a prefetched lot or tile ready when first needed.
//
// Queries for other lanes: Fog.LotClouded(lotId) (script) / AtlasFogLotClouded (native, lane D's loader budget: 1
// clouded, 2 clouded and a Sim waits); Fog.Mark(tx, tz, pending, terrainMs, routingMs) / AtlasFogMarkTile (lane E's
// strip build puts a general cloud over the entered tile until its terrain is ready).
//
// Leaks: the tracker, the hold table, the prefetch list and every cloud effect are dropped at world quit and world start.
using System;
using System.Collections.Generic;
using Sims3.Gameplay;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Objects.Vehicles;
using Sims3.SimIFace;

namespace Atlas
{
    public static class Fog
    {
        public const string kBuild = "fog-1";   // read back by the queue
        internal const int kBitStages = 256, kBitGate = 512, kBitPrefetch = 1024;
        const int kNpcLines = 100;
        static readonly FogCore.Tracker sT = new FogCore.Tracker();
        static readonly Dictionary<ulong, Vector3> sCentre = new Dictionary<ulong, Vector3>();   // pending lots' centres (clouds)
        internal static bool sGate;   // CrossGate live and the hooks in: read by the route hooks
        internal static bool AllHooked;   // all four route hooks in
        internal static bool UseHooked;   // the interaction start touch gate in (§8.8.49)
        static bool sHooked, sBooted, sStages, sPrefetch;
        static int sNpcLines, sNpcQuiet, sFaults;
        static string sHookState = "not booted";

        static void Say(string line) { AtlasNative.Say(line); }
        static int Now() { return System.Environment.TickCount; }
        static void Fault(string step, Exception e) { if (++sFaults <= 3) Say("atlas:fog FAULT step=" + step + " " + e.GetType().Name + ": " + e.Message); }

        // ---- boot: the gate swaps go in before the game compiles DoRoute (first world load start) ----
        public static void Boot()
        {
            if (sBooted) return;
            if (!AtlasNative.Decided("fog", AtlasNative.kRings, BootLate)) return;   // not known yet (docs/031 §16.2): retried
            if (!AtlasNative.Has(AtlasNative.kRings)) { sBooted = true; return; }     // never call a missing internal call
            int gate;
            try { gate = RingsNative.FogSwitch(1); } catch (Exception) { return; }
            sBooted = true;
            if (gate != 1) { sHookState = "off"; return; }
            string a = FreezeSwap.Patch(typeof(SimRoutingComponent), "DoRoute", new Type[] { typeof(Route) }, typeof(FgSimRouteHook), "DoRouteHook", "DoRouteOrig");
            string b = FreezeSwap.Patch(typeof(CarRoutingComponent), "DoRoute", new Type[] { typeof(Route) }, typeof(FgCarRouteHook), "DoRouteHook", "DoRouteOrig");
            string c = FreezeSwap.Patch(typeof(BoatRoutingComponent), "DoRoute", new Type[] { typeof(Route) }, typeof(FgBoatRouteHook), "DoRouteHook", "DoRouteOrig");
            string d = FreezeSwap.Patch(typeof(Sims3.Gameplay.Objects.Island.Houseboat), "DoRoute", new Type[] { typeof(Sim), typeof(Route) }, typeof(FgHouseboatRouteHook), "DoRouteHook", "DoRouteOrig");
            string e = FreezeSwap.Patch(typeof(Sims3.Gameplay.Interactions.InteractionInstance), "RunInteractionWithoutCleanup", Type.EmptyTypes, typeof(RdUseHook), "RunHook", "RunOrig");
            UseHooked = e == null;   // Rebase RdLazy (§8.8.49): the interaction start touch gate
            sHooked = a == null;   // the Sim hook is the gate; the others add driving and sailing
            AllHooked = a == null && b == null && c == null && d == null;   // Rebase RdLazy (§8.8.48) needs every route kind gated
            sHookState = "sim " + In(a) + ", car " + In(b) + ", boat " + In(c) + ", houseboat " + In(d) + ", interaction start " + In(e);
            Say("atlas:fog gate " + kBuild + " hooks " + sHookState + (sHooked ? "" : " (CrossGate stays off: no route is held)"));
        }
        public static void BootLate() { if (!sBooted) Boot(); }
        static string In(string refused) { return refused == null ? "in" : "REFUSED " + refused; }

        // Every update while hooked: which bodies a call to SimRoutingComponent.DoRoute runs, and in what order with ts3fixes
        // BlockedUse (FogCore.ChainWalk / ChainState), from the MonoMethod structs. Said at the first update and again when it
        // changes (ts3fixes may swap at app startup, before us, or at first world load finished, after us). Car, boat and
        // houseboat DoRoute: ts3fixes swaps none of them, ours is alone there.
        static IntPtr sTgt, sOurH, sOurS, sBuH, sBuS;
        static string sChain;
        static void ChainReadBack()
        {
            if (!sHooked) return;
            string state;
            try
            {
                if (sTgt == IntPtr.Zero)
                {
                    const System.Reflection.BindingFlags all = System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.DeclaredOnly;
                    Type bu = null;
                    foreach (System.Reflection.Assembly asm in AppDomain.CurrentDomain.GetAssemblies())
                        if ((bu = asm.GetType("Ts3Fixes.Fixes+BuRouteHook")) != null) break;
                    System.Reflection.MethodInfo buH = bu == null ? null : bu.GetMethod("RouteHook", all), buS = bu == null ? null : bu.GetMethod("RouteOrig", all);
                    if (buH != null && buS != null) { sBuH = buH.MethodHandle.Value; sBuS = buS.MethodHandle.Value; }
                    sOurH = typeof(FgSimRouteHook).GetMethod("DoRouteHook", all).MethodHandle.Value;
                    sOurS = typeof(FgSimRouteHook).GetMethod("DoRouteOrig", all).MethodHandle.Value;
                    sTgt = typeof(SimRoutingComponent).GetMethod("DoRoute", all, null, new Type[] { typeof(Route) }, null).MethodHandle.Value;   // swap-safe: only its MethodHandle is read (chain read-back), never invoked; the name is kept by a swap: found as before
                }
                long ourH = Id(sOurH), buHook = sBuH == IntPtr.Zero ? 0 : Id(sBuH);
                List<long> walk = FogCore.ChainWalk(Id(sTgt), ourH, Id(sOurS), buHook, sBuH == IntPtr.Zero ? 0 : Id(sBuS));
                state = FogCore.ChainState(walk, ourH, buHook, ClassName(FogCore.IdClass(walk[walk.Count - 1])) == "SimRoutingComponent");
            }
            catch (Exception e) { state = "FAULT read-back " + e.GetType().Name; }
            if (state == sChain) return;
            sChain = state;
            Say("atlas:fog gate chain: " + state + "; hooks " + sHookState);
        }
        static int At(IntPtr p, int off) { return System.Runtime.InteropServices.Marshal.ReadInt32(new IntPtr(p.ToInt32() + off)); }
        static long Id(IntPtr m) { return FogCore.MethodId(At(m, 8), At(m, 4)); }
        // MonoClass name pointer at +0x34 [verified s3 docs/04]; read byte by byte (no string marshalling in the game's mscorlib needed)
        static string ClassName(int klass)
        {
            if (klass == 0) return "";
            IntPtr s = new IntPtr(At(new IntPtr(klass), 0x34));
            if (s == IntPtr.Zero) return "";
            char[] c = new char[64];
            int n = 0;
            for (byte b; n < c.Length && (b = System.Runtime.InteropServices.Marshal.ReadByte(new IntPtr(s.ToInt32() + n))) != 0; n++) c[n] = (char)b;
            return new string(c, 0, n);
        }

        // ---- per pager update ----
        internal static void Update(int live)
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return; // never call a missing internal call (icall-guard-check)
            sStages = (live & kBitStages) != 0; sPrefetch = (live & kBitPrefetch) != 0;
            sGate = sHooked && (live & kBitGate) != 0;
            if ((live & (kBitStages | kBitGate | kBitPrefetch)) == 0) return;
            ChainReadBack();
            try
            {
                if (!GameStates.IsLiveState || GameStates.IsTravelling) return;   // stages keep their last state
                Dictionary<ulong, bool> pending = new Dictionary<ulong, bool>();
                PendingLots(pending);
                sT.Begin();
                int n = RingsNative.FogTiles();
                for (int i = 0; i < n; i++)
                    sT.Tile(RingsNative.FogTileAt(i, 0), RingsNative.FogTileAt(i, 1), RingsNative.FogTileAt(i, 2) == 1, RingsNative.FogTileAt(i, 3), RingsNative.FogTileAt(i, 4));
                sCentre.Clear(); sAreas.Clear();
                List<Lot> wantLots = new List<Lot>();
                foreach (object o in LotManager.AllLots)
                {
                    Lot lot = o as Lot;
                    if (lot == null || lot.IsWorldLot) continue;
                    Vector3 c = lot.GetCenterPosition();
                    bool p = pending.ContainsKey(lot.LotId);
                    sT.Lot(lot.LotId, FogCore.Tile(c.x), FogCore.Tile(c.z), p);
                    if (p) { sCentre[lot.LotId] = c; wantLots.Add(lot); AddArea(lot); }
                }
                List<string> lines = new List<string>();
                sT.Commit(Now(), lines);
                foreach (string l in lines) Say(l);
                List<ulong> ids = new List<ulong>(); List<long> tiles = new List<long>();
                sT.Clouded(ids, tiles);
                RingsNative.FogBegin();
                foreach (ulong id in ids) RingsNative.FogLot((uint)id, (uint)(id >> 32), Waited(id) ? 2 : 1);
                RingsNative.FogCommit();
                if (sPrefetch) Plan(wantLots);
                else { sPrefetchLots.Clear(); RingsNative.FogNext(0, 0, 0); }
            }
            catch (Exception e) { Fault("update", e); }
        }

        // pending lots' corners for the path check (FogCore.FirstBlocked); a lot without corners is caught at the route's end
        static readonly List<FogCore.Area> sAreas = new List<FogCore.Area>();
        static void AddArea(Lot lot)
        {
            try
            {
                Corners k = lot.Corners;
                if (k == null) return;
                FogCore.Area a = new FogCore.Area(); a.Lot = lot.LotId; a.Xs = new float[4]; a.Zs = new float[4];
                for (int i = 0; i < 4; i++) { Vector3 q = k[i]; a.Xs[i] = q.x; a.Zs[i] = q.z; }
                sAreas.Add(a);
            }
            catch (Exception) { }
        }

        // born lots still empty (the one in flight included) and the P1 dropped lot
        static void PendingLots(Dictionary<ulong, bool> into)
        {
            if (!AtlasNative.Has(AtlasNative.kBorn)) return; // never call a missing internal call (icall-guard-check)
            int n = Native.BornCount();
            for (int i = 0; i < n; i++) into[Native.BornId(i)] = true;
            ulong d = PagedLots.DroppedLot();
            if (d != 0) into[d] = true;
        }
        static bool PendingNow(ulong lotId)
        {
            if (lotId == 0) return false;
            if (PagedLots.DroppedLot() == lotId) return true;
            if (!AtlasNative.Has(AtlasNative.kBorn)) return false; // never call a missing internal call (icall-guard-check)
            int n = Native.BornCount();
            for (int i = 0; i < n; i++) if (Native.BornId(i) == lotId) return true;
            return false;
        }

        // ---- queries for other lanes ----
        // the lot has a cloud now (pending content); false when the fog is off
        public static bool LotClouded(ulong lotId) { return sT.LotPending(lotId); }
        // FogStages live: PagedLots.LotClouded (loader A's clouded budget, step 7a) asks the fog instead of its camera rule
        internal static bool Live { get { return sStages; } }
        // a producer's terrain mark for window tile (tx, tz) (floor(metres / 2048)); harness entry too
        public static string Mark(int tx, int tz, int pending, int terrainMs, int routingMs)
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return "skipped: " + AtlasNative.Missing(AtlasNative.kRings); // never call a missing internal call (icall-guard-check)
            RingsNative.FogMark(tx, tz, pending, terrainMs, routingMs);
            return "marked " + FogCore.TileName(tx, tz) + (pending != 0 ? " pending" : " done");
        }

        // ---- crossing gate ----
        sealed class Held { public ulong Lot; public int Tx, Tz, AtM, LenM, HeldMs; public bool Household, Top, Terrain, Approached; public int T0; public Route Edge; public float DestX, DestZ; }
        static readonly Dictionary<ulong, Held> sHeld = new Dictionary<ulong, Held>();   // by Sim object id

        // docs/066 §3 (Rings.PixelViews): the end of each household-scope route held here is a pixel ring viewer, so the
        // far side is R0 before the Sim crosses (a held route has not started: the Sim's current route does not show it)
        internal static void HeldGoals()
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return; // never call a missing internal call (icall-guard-check)
            foreach (Held h in sHeld.Values) if (h.Household) RingsNative.PxGoal((int)Math.Floor(h.DestX), (int)Math.Floor(h.DestZ));
        }

        internal static bool Waited(ulong lotId) { foreach (Held h in sHeld.Values) if (h.Lot == lotId) return true; return false; }

        internal static bool HouseholdOf(Sim s)
        {
            try
            {
                Household hh = Household.ActiveHousehold;
                return FogCore.HouseholdScope(s == Sim.ActiveActor, hh != null && s.Household == hh, s.SimDescription != null, s.Household != null);
            }
            catch (Exception) { return true; }   // unknown scope counts as household
        }

        static bool SaveOrTravel()
        {
            try { return GameStates.IsTravelling || Sims3.Gameplay.UI.Responder.Instance.OptionsModel.SaveGameInProgress; } catch (Exception) { return true; }
        }

        static void HoldLine(bool household, string line)
        {
            if (household || ++sNpcLines <= kNpcLines) Say(line); else sNpcQuiet++;
        }

        // Hold results for the DoRoute hooks (they loop on Hold, at most kRounds times, then run the route)
        internal const int kRun = 0, kFail = -1, kRecheck = 1, kApproach = 2, kRounds = 8;
        internal static int sHookCalls;
        // the walk to the edge threw (a reset): the hold record goes, counted on the tile
        internal static void Drop(Sim sim)
        {
            Held h;
            try { if (sim != null && sHeld.TryGetValue(sim.ObjectId.Value, out h)) { sHeld.Remove(sim.ObjectId.Value); sT.Hold(h.Tx, h.Tz, h.HeldMs, h.Household); } } catch (Exception) { }
        }
        // vehicles: false = the route fails (an NPC driver gave up)
        internal static bool HoldVehicle(Sim driver, Route r)
        {
            for (int k = 0; k < kRounds; k++)
            {
                Route edge;
                int g = Hold(driver, r, false, out edge);
                if (g == kFail) return false;
                if (g == kRun) return true;
            }
            return true;
        }

        // The route's path, sampled every FogCore.kPathStepM from where the Sim stands to the end (index 0 = the Sim)
        internal static int Samples(Sim sim, Route r, out float[] px, out float[] pz, out float step)
        {
            float len = r.GetRouteLength();
            int n = len > 0f ? Math.Min(512, (int)Math.Ceiling(len / FogCore.kPathStepM) + 1) : 1;
            step = n > 1 ? len / (n - 1) : 0f;
            px = new float[n + 1]; pz = new float[n + 1];
            Vector3 at = sim.Position; px[0] = at.x; pz[0] = at.z;
            Vector3 tan = Vector3.UnitX; int node = 0;
            for (int i = 1; i < n; i++) { Vector3 p = r.GetPointAtDistanceOnPathway(i * step, ref tan, ref node); px[i] = p.x; pz[i] = p.z; }
            Vector3 dest;
            if (r.GetDestPoint(out dest)) { px[n] = dest.x; pz[n] = dest.z; n++; }   // the end itself, even when the path is short
            return n;
        }

        // From the DoRoute hooks, on the Sim's own task. kRun: run the route. kFail: an NPC gave up (the route fails).
        // kApproach: run `edge` first (the Sim walks its own way to 3 m before the pending content), then call again.
        // kRecheck: held and released, the route was replanned; call again to check the new path.
        internal static int Hold(Sim sim, Route r, bool mayApproach, out Route edge)
        {
            edge = null;
            if (!sGate || sim == null || r == null) return kRun;
            Held h = null; int act = FogCore.kGo; string end = null; ulong simId = 0;
            try
            {
                if (sim.HasBeenDestroyed || !r.PlanResult.Succeeded()) return kRun;   // EA's failure path owns a failed plan
                simId = sim.ObjectId.Value;
                if (!sHeld.TryGetValue(simId, out h)) h = null;
                if (h != null && ReferenceEquals(r, h.Edge)) return kRun;   // the walk to the edge re-enters this hook: it runs
                if (h != null && h.Edge == null && !h.Approached) h = null;   // shortcut: a stale record (no live hold) is replaced
                if (h == null)
                {
                    sHookCalls++;
                    float[] px, pz; float step;
                    int n = Samples(sim, r, out px, out pz, out step);
                    ulong lot; bool terrain;
                    int i = FogCore.FirstBlocked(px, pz, n, sT.TerrainPending, sAreas, out lot, out terrain);
                    Vector3 dest;
                    ulong destLot = 0;
                    if (r.GetDestPoint(out dest)) { Lot dl = LotManager.GetLotAtPoint(dest); destLot = dl != null && !dl.IsWorldLot ? dl.LotId : 0; }
                    bool destPending = PendingNow(destLot);
                    sT.Need(destLot, FogCore.Tile(px[n - 1]), FogCore.Tile(pz[n - 1]), destPending, sT.TerrainPending(FogCore.Tile(px[n - 1]), FogCore.Tile(pz[n - 1])));
                    if (i < 0 && destPending && (sim.LotCurrent == null || sim.LotCurrent.LotId != destLot)) { i = n - 1; lot = destLot; terrain = false; }   // a pending end lot without corners in the area table
                    if (i < 0) return kRun;
                    h = new Held(); h.Lot = terrain ? 0 : lot; h.Terrain = terrain; h.Tx = FogCore.Tile(px[i]); h.Tz = FogCore.Tile(pz[i]);
                    h.Household = HouseholdOf(sim); h.T0 = Now(); h.AtM = (int)(Math.Min(i, n - 1) * step); h.LenM = (int)r.GetRouteLength();
                    h.DestX = px[n - 1]; h.DestZ = pz[n - 1];   // the route's end (Samples puts it last)
                    sHeld[simId] = h;
                    HoldLine(h.Household, Who(simId, h) + " tile " + FogCore.TileName(h.Tx, h.Tz) + " why=" + (terrain ? "terrain" : "lot") + " held path " + h.AtM + "/" + h.LenM + " m");
                    if (mayApproach && h.AtM > FogCore.kApproachMinM)
                    {
                        Vector3 tan = Vector3.UnitX; int node = 0;
                        Vector3 p = r.GetPointAtDistanceOnPathway(h.AtM - FogCore.kEdgeBackM, ref tan, ref node);
                        Route e = sim.CreateRoute();
                        if (e != null && e.PlanToPoint(p).Succeeded())
                        {
                            h.Approached = true; h.Edge = e; edge = e;
                            HoldLine(h.Household, Who(simId, h) + " walks to the edge (" + (int)(h.AtM - FogCore.kEdgeBackM) + " m) then waits");
                            return kApproach;
                        }
                    }
                }
                h.Edge = null;   // back from the walk to the edge (or none): the wait starts
                int last = Now();
                while (true)
                {
                    bool lotPending = h.Lot != 0 && PendingNow(h.Lot), terrainPending = h.Terrain && sT.TerrainPending(h.Tx, h.Tz);
                    act = FogCore.Gate(terrainPending, false, lotPending, false, h.Household, h.HeldMs);
                    if (act != FogCore.kHold && act != FogCore.kTop) break;
                    if (act == FogCore.kTop && !h.Top) { h.Top = true; HoldLine(h.Household, Who(simId, h) + " top priority after " + h.HeldMs + " ms"); }
                    if (!sGate || sim.HasBeenDestroyed || sim.HasExitReason() || !GameStates.IsLiveState || SaveOrTravel()) { end = "ended (cancel, save, travel or gate off)"; act = FogCore.kGo; break; }
                    Simulator.Sleep(10);
                    int now = Now();
                    h.HeldMs += Math.Min(Math.Max(0, unchecked(now - last)), 1000);   // a pause is not counted as waiting
                    last = now;
                }
            }
            catch (Exception e) { Fault("hold", e); end = "ended (fault)"; act = FogCore.kGo; }
            if (h == null) return kRun;
            sHeld.Remove(simId);
            sT.Hold(h.Tx, h.Tz, h.HeldMs, h.Household);
            if (end == null) end = act == FogCore.kGiveUp ? "gave up" : act == FogCore.kCeiling ? "ceiling" : "released";
            HoldLine(h.Household, Who(simId, h) + " " + end + " after " + h.HeldMs + " ms"
                + (act == FogCore.kGiveUp ? " (route fails, NPC replans)" : act == FogCore.kCeiling ? " (route goes as in vanilla)" : ""));
            try
            {
                if (act == FogCore.kGiveUp) { sim.AddExitReason(ExitReason.RouteFailed); return kFail; }
                // the lot or ground changed while the Sim waited, or it walked to the edge: replan from where it stands, as EA
                // does after a push (SimRoutingComponent.DoRoute); a failed replan takes EA's failure path
                if (end == "released" || h.Approached) r.Replan();
            }
            catch (Exception e) { Fault("hold-end", e); }
            return end == "released" ? kRecheck : kRun;
        }
        static string Who(ulong simId, Held h) { return "Edge hold: sim 0x" + simId.ToString("X16") + " lot 0x" + h.Lot.ToString("X16") + " household=" + (h.Household ? 1 : 0); }

        // 7c: a lot a Sim waits to enter jumps Born's load queue (household holds first, the top-priority ones first)
        internal static ulong QueueJump(out string why)
        {
            why = null; Held best = null;
            foreach (Held h in sHeld.Values)
            {
                if (h.Lot == 0) continue;
                if (best == null || (h.Top && !best.Top) || (h.Household && !best.Household && h.Top == best.Top)) best = h;
            }
            if (best == null || !PendingNow(best.Lot)) return 0;
            why = best.Household ? "fog gate: household Sim waits" : "predict fog gate: NPC waits";   // "predict": not a household reason
            return best.Lot;
        }
        // a household Sim held > 10 s for this lot: loader A finishes it now
        internal static bool Hurry(ulong lotId) { foreach (Held h in sHeld.Values) if (h.Lot == lotId && h.Top) return true; return false; }

        // ---- prefetch ----
        static readonly List<ulong> sPrefetchLots = new List<ulong>();
        static void Plan(List<Lot> lots)
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return; // never call a missing internal call (icall-guard-check)
            sPrefetchLots.Clear();
            Household hh = Household.ActiveHousehold;
            if (hh == null) { RingsNative.FogNext(0, 0, 0); return; }
            List<Vector3> views = Rings.Viewers(hh, new List<Sim>());
            float horizon = 3f * (AtlasNative.Has(AtlasNative.kP1) ? Native.FarM() : 150f);
            List<FogCore.Want> wants = new List<FogCore.Want>();
            List<long> general = new List<long>();
            sT.GeneralTiles(general);
            foreach (long k in general)
            {
                FogCore.Want w = new FogCore.Want(); w.Terrain = true; w.Tx = FogCore.KeyX(k); w.Tz = FogCore.KeyZ(k); w.Dist = float.MaxValue;
                foreach (Vector3 v in views) w.Dist = Math.Min(w.Dist, FogCore.TileDist(w.Tx, w.Tz, v.x, v.z));
                wants.Add(w);
            }
            foreach (Lot lot in lots)
            {
                Vector3 c = sCentre[lot.LotId];
                FogCore.Want w = new FogCore.Want(); w.Lot = lot.LotId; w.Tx = FogCore.Tile(c.x); w.Tz = FogCore.Tile(c.z); w.Dist = float.MaxValue;
                w.TilePending = sT.TerrainPending(w.Tx, w.Tz);
                foreach (Vector3 v in views) w.Dist = Math.Min(w.Dist, PagedLots.Dist(v, lot));
                wants.Add(w);
            }
            bool next = false;
            ulong dropped = PagedLots.DroppedLot();
            foreach (FogCore.Want w in FogCore.PrefetchOrder(wants, horizon))
            {
                if (w.Terrain) { if (!next) { next = true; RingsNative.FogNext(1, w.Tx, w.Tz); sT.PrefetchedTile(w.Tx, w.Tz); } }
                else if (!w.TilePending && w.Lot == dropped) DecodeAhead(w.Lot);   // the P1 page: decoded on lane D's worker before loadA
                else if (!w.TilePending) sPrefetchLots.Add(w.Lot);
            }
            if (!next) RingsNative.FogNext(0, 0, 0);
        }
        // step 7b ([PagedLots] DecodeAhead=1): once per lot; 1 started, 2 done already, 0 busy (asked again next update), <0 off
        static ulong sAheadLot;
        static void DecodeAhead(ulong lotId)
        {
            if (lotId == sAheadLot || !AtlasNative.Has(AtlasNative.kP1)) return; // never call a missing internal call (icall-guard-check)
            int r = Native.P1DecodeAhead(lotId);
            if (r == 0) return;
            sAheadLot = lotId; sT.Prefetched(lotId);
            Say("atlas:fog prefetch decode-ahead lot=0x" + lotId.ToString("X16") + " rc=" + r);
        }

        // Born.Tick: the nearest pending lot prefetch wants (0 none); Prefetched when its page-in starts
        internal static ulong PrefetchNext(int nth) { return sPrefetch && nth < sPrefetchLots.Count ? sPrefetchLots[nth] : 0; }
        internal static void Prefetched(ulong lotId) { sT.Prefetched(lotId); }

        // ---- clouds per stage (Island Paradise's cloud effect, as EdgeClouds) ----
        static readonly Dictionary<string, VisualEffect> sFx = new Dictionary<string, VisualEffect>();
        static int sFxRev = -1, sFxX = int.MinValue, sFxZ;
        internal static int CloudCount { get { return sFx.Count; } }

        internal static void CloudsClear(string why)
        {
            int n = sFx.Count;
            foreach (VisualEffect e in sFx.Values) try { e.Stop(VisualEffect.TransitionType.HardTransition); e.Dispose(); } catch (Exception) { }
            sFx.Clear(); sFxRev = -1; sFxX = int.MinValue;
            if (n > 0 && why != null) Say("atlas:fog clouds cleared n=" + n + " why=" + why);
        }

        // live bit 256: a cloud per pending lot on ready ground and a grid of clouds over general tiles, inside the camera's
        // D1 box, nearest the camera first, at most MaxClouds; changed in place when a stage or lot changes
        internal static void CloudsUpdate(int live)
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return; // never call a missing internal call (icall-guard-check)
            if ((live & kBitStages) == 0) { if (sFx.Count > 0) CloudsClear("switch-off"); return; }
            try
            {
                int why = Rings.LiftWhy(Household.ActiveHousehold);
                if (why != Rings.kOk && why != Rings.kNoHousehold) { if (sFx.Count > 0) CloudsClear("lifted-" + why); return; }
                string name = Rings.EffectName();
                if (name == null) return;
                int sq = RingsNative.SquareM(), d1 = RingsNative.D1Rings(), max = RingsNative.MaxClouds();
                Vector3 c = CameraController.GetTarget();
                int sx = (int)Math.Floor(c.x / sq), sz = (int)Math.Floor(c.z / sq);
                if (sx == sFxX && sz == sFxZ && sT.Rev == sFxRev) return;
                float x0 = (sx - d1) * sq, x1 = (sx + d1 + 1) * sq, z0 = (sz - d1) * sq, z1 = (sz + d1 + 1) * sq;
                List<KeyValuePair<float, KeyValuePair<string, Vector3>>> cand = new List<KeyValuePair<float, KeyValuePair<string, Vector3>>>();
                List<ulong> ids = new List<ulong>(); List<long> tiles = new List<long>();
                sT.Clouded(ids, tiles);
                for (int i = 0; i < ids.Count; i++)
                {
                    Vector3 p;
                    if (sT.StageOf(FogCore.KeyX(tiles[i]), FogCore.KeyZ(tiles[i])) == FogCore.kGeneral || !sCentre.TryGetValue(ids[i], out p)) continue;   // general tiles: the tile grid covers it
                    if (p.x < x0 || p.x > x1 || p.z < z0 || p.z > z1) continue;
                    cand.Add(Cand("l" + ids[i].ToString("X"), p.x, p.z, c));
                }
                List<long> general = new List<long>();
                sT.GeneralTiles(general);
                float step = sq / 2f;
                foreach (long k in general)
                {
                    float tx0 = Math.Max(x0, FogCore.KeyX(k) * FogCore.kTileM), tx1 = Math.Min(x1, (FogCore.KeyX(k) + 1) * FogCore.kTileM);
                    float tz0 = Math.Max(z0, FogCore.KeyZ(k) * FogCore.kTileM), tz1 = Math.Min(z1, (FogCore.KeyZ(k) + 1) * FogCore.kTileM);
                    for (float gx = (float)Math.Ceiling(tx0 / step) * step; gx < tx1; gx += step)
                        for (float gz = (float)Math.Ceiling(tz0 / step) * step; gz < tz1; gz += step)
                            cand.Add(Cand("t" + (int)gx + "," + (int)gz, gx, gz, c));
                }
                cand.Sort(delegate(KeyValuePair<float, KeyValuePair<string, Vector3>> a, KeyValuePair<float, KeyValuePair<string, Vector3>> b) { return a.Key.CompareTo(b.Key); });
                Dictionary<string, Vector3> want = new Dictionary<string, Vector3>();
                for (int i = 0; i < cand.Count && want.Count < max; i++) want[cand[i].Value.Key] = cand[i].Value.Value;
                int removed = 0, added = 0;
                foreach (string key in new List<string>(sFx.Keys))
                {
                    if (want.ContainsKey(key)) continue;
                    try { sFx[key].Stop(VisualEffect.TransitionType.SoftTransition); sFx[key].Dispose(); } catch (Exception) { }
                    sFx.Remove(key); removed++;
                }
                foreach (KeyValuePair<string, Vector3> kv in want)
                {
                    if (sFx.ContainsKey(kv.Key)) continue;
                    VisualEffect e = VisualEffect.Create(name);
                    if (e == null) continue;
                    e.SetPosAndOrient(new Vector3(kv.Value.x, World.GetTerrainHeight(kv.Value.x, kv.Value.z), kv.Value.z), Vector3.UnitX, Vector3.UnitY);
                    e.Start();
                    sFx[kv.Key] = e; added++;
                }
                sFxX = sx; sFxZ = sz; sFxRev = sT.Rev;
                RingsNative.Clouds(Rings.EdgeCount + sFx.Count);
                if (added + removed > 0) Say("atlas:fog clouds n=" + sFx.Count + " (+" + added + " -" + removed + ") of " + cand.Count + " wanted, cap " + max + ", square " + sx + "," + sz);
            }
            catch (Exception e) { Fault("clouds", e); CloudsClear("fault"); }
        }
        static KeyValuePair<float, KeyValuePair<string, Vector3>> Cand(string key, float x, float z, Vector3 cam)
        {
            float dx = x - cam.x, dz = z - cam.z;
            return new KeyValuePair<float, KeyValuePair<string, Vector3>>(dx * dx + dz * dz, new KeyValuePair<string, Vector3>(key, new Vector3(x, 0f, z)));
        }

        // ---- world start / quit, status ----
        internal static void WorldStart() { CloudsClear(null); sT.Clear(); sHeld.Clear(); sPrefetchLots.Clear(); sCentre.Clear(); sAreas.Clear(); sNpcLines = 0; sAheadLot = 0; }
        internal static void Quit()
        {
            if (sT.Holds + sT.Hits + sHookCalls > 0 || sHeld.Count > 0 || sNpcQuiet > 0)
                Say("atlas:fog quit: gate checks " + sHookCalls + ", edge holds " + sT.Holds + " (" + (long)sT.HoldMs + " ms, household max " + sT.HhMaxMs + " ms), prefetch hits " + sT.Hits
                    + ", still held " + sHeld.Count + ", NPC hold lines not written " + sNpcQuiet + ", tiles tracked " + sT.TilesTracked);
            sGate = false;
            CloudsClear("world-quit");
            sT.Clear(); sHeld.Clear(); sPrefetchLots.Clear(); sCentre.Clear(); sAreas.Clear(); sNpcQuiet = 0; sAheadLot = 0; sHookCalls = 0;
        }

        // harness: counters
        public static Dictionary<string, object> Status()
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            r["build"] = kBuild; r["hooks"] = sHookState; r["gate"] = sGate; r["stages"] = sStages; r["prefetch"] = sPrefetch;
            r["holds"] = sT.Holds; r["holdMs"] = (long)sT.HoldMs; r["householdMaxMs"] = sT.HhMaxMs; r["prefetchHits"] = sT.Hits;
            r["held"] = sHeld.Count; r["hookCalls"] = sHookCalls; r["clouds"] = sFx.Count; r["tiles"] = sT.TilesTracked; r["faults"] = sFaults;
            return r;
        }
    }

    // CrossGate swaps (Fog.Boot). `this` is the real component; the stubs get EA's (or the previous swap's) body. Each hook
    // loops on Fog.Hold (at most Fog.kRounds): a Sim may first walk to the edge (kApproach), a released route is replanned
    // and its new path checked again (kRecheck). Vehicles never approach: the driver waits where the vehicle stands.
    // §8.8.49 RdLazy touch gate: every interaction runs through RunInteractionWithoutCleanup (RunInteraction, the queue,
    // immediate interactions, routing's owner interaction) [verified in the decompiled script DLLs: every caller]
    public class RdUseHook
    {
        public bool RunHook()
        {
            Sims3.Gameplay.Interactions.InteractionInstance ii = (Sims3.Gameplay.Interactions.InteractionInstance)(object)this;
            object actor = null, target = null;
            try { actor = ii.InstanceActor; target = ii.Target; } catch (Exception) { }
            Rebase.LazyUse(actor, target);
            return RunOrig();
        }
        public bool RunOrig() { return false; }
    }
    public class FgSimRouteHook
    {
        public bool DoRouteHook(Route r)
        {
            Sim s = ((SimRoutingComponent)(object)this).OwnerSim;
            Rebase.LazyRoute(s, s, r);   // §8.8.48: pending holders this route can reach shift first (no-op without a lazy slide)
            if (!Fog.sGate) return DoRouteOrig(r);
            object ra = RouteAware.Begin(this, s, r, false);   // route-aware paging: the route's record (and a plan our mark failed)
            try
            {
                for (int k = 0; k < Fog.kRounds; k++)
                {
                    Route edge;
                    int g = Fog.Hold(s, r, true, out edge);
                    if (g == Fog.kFail) return false;
                    if (g == Fog.kRun) break;
                    if (g != Fog.kApproach) continue;
                    bool walked = false;
                    try { DoRouteOrig(edge); walked = true; } finally { if (!walked) Fog.Drop(s); }   // a reset during the walk: no hold left behind
                }
                return DoRouteOrig(r);
            }
            finally { RouteAware.End(ra); }
        }
        public bool DoRouteOrig(Route r) { return false; }
    }
    public class FgCarRouteHook
    {
        public bool DoRouteHook(Route r)
        {
            Vehicle v = ((CarRoutingComponent)(object)this).OwnerVehicle;
            Rebase.LazyRoute(v, v == null ? null : v.Driver, r);   // §8.8.48
            if (!Fog.sGate) return DoRouteOrig(r);
            object ra = RouteAware.Begin(this, v == null ? null : v.Driver, r, true);
            try
            {
                if (v != null && !Fog.HoldVehicle(v.Driver, r)) return false;
                return DoRouteOrig(r);
            }
            finally { RouteAware.End(ra); }
        }
        public bool DoRouteOrig(Route r) { return false; }
    }
    public class FgBoatRouteHook
    {
        public bool DoRouteHook(Route r)
        {
            Sims3.Gameplay.Interfaces.IBoat b = ((BoatRoutingComponent)(object)this).OwnerVehicle;
            Rebase.LazyRoute(b, b == null ? null : b.GetDriver() as Sim, r);   // §8.8.48
            if (!Fog.sGate) return DoRouteOrig(r);
            object ra = RouteAware.Begin(this, b == null ? null : b.GetDriver() as Sim, r, true);
            try
            {
                if (b != null && !Fog.HoldVehicle(b.GetDriver(), r)) return false;
                return DoRouteOrig(r);
            }
            finally { RouteAware.End(ra); }
        }
        public bool DoRouteOrig(Route r) { return false; }
    }
    public class FgHouseboatRouteHook
    {
        public bool DoRouteHook(Sim driver, Route r)
        {
            Rebase.LazyRoute(this, driver, r);   // §8.8.48: the houseboat is `this`
            if (!Fog.sGate) return DoRouteOrig(driver, r);
            object ra = RouteAware.Begin(this, driver, r, true);
            try
            {
                if (!Fog.HoldVehicle(driver, r)) return false;
                return DoRouteOrig(driver, r);
            }
            finally { RouteAware.End(ra); }
        }
        public bool DoRouteOrig(Sim driver, Route r) { return false; }
    }
}
