// Boundless Atlas script half of the rings build (docs/029): drives the fog tick, feeds the imposter pager its viewer
// points and lots, and owns the script side of the paged-lot save guard. Native half: native/atlas/rings.cpp. Idle
// unless atlas.asi runs with [Rings] Fog=1, [Rings] ImposterPager=1, [PagedLots] SaveGuard=1 or a [Pixels] switch (the internal calls are
// registered only then; the first call throws and the task never starts).
//
// Household Sims: every Sim of the active household, the selected Sim and every Sim of unknown scope (no household or
// no description) is a viewer point, so their squares are never D0. Exempt lots (never vetoed): the active lot, every
// lot the household owns (home and property), and for each of those Sims its current lot, home lot, the lot of its
// head interaction's target and the lot its route ends on. A Sim whose lots cannot be read lifts the whole veto. No active household = no viewer point = nothing vetoed. The pager only hides a far lot's picture: no Sim
// changes. [Experimental] HouseholdToo does not apply (nothing here is household-exempt work).
using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using Sims3.Gameplay;
using Sims3.Gameplay.Abstracts;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Interactions;
using Sims3.Gameplay.Utilities;
using Sims3.SimIFace;

namespace Atlas
{
    // Registered by atlas.asi (rings.cpp) once the script host exists, only when one of the three switches is on.
    public static class RingsNative
    {
        // fog check (every tick), runtime switch re-read, periodic summary; bit 1 fog, 2 pager, 4 save guard live
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Tick();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int SquareM();
        // positions in whole metres (x, z). One pager update: Begin, Viewer per viewer point, Lot per lot (1 = D0), Commit (why: 0 in force, else lifted)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Begin();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Viewer(int x, int z);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Lot(ulong lotId, int x, int z, int exempt);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Commit(int why);
        // world quit: fog restored, veto lifted, paged list cleared, summary line
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Quit();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Summary(string tag);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Say(string line);
        // save guard block source 0 (p1-damaged) or 3 (harness-test); null or "" clears it
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void SaveBlock(int source, string why);
        // 1 once when a RegenImposter of this lot was blocked while it was paged
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int RegenOwed(ulong lotId);
        // counters: 0 fog applies, 1 reapplies, 2 restores, 3 vetoes, 4 drops, 5 shown, 6 refused, 7 allowed, 8 regen
        // blocked, 9 dirty held, 10 faults, 11 quiet lines; 100 lots in D0 now
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Count(int what);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int MaxClouds();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int D1Rings();
        // world bounds in whole metres (WorldManager+0xB4..+0xC0, docs/021 §8): 0 min x, 1 min z, 2 max x, 3 max z
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Bound(int what);
        // world load: clears the save blocks, the paged list and the veto set of a previous world
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void WorldStart();
        // block source of a refused save since the last call, -1 none
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Refused();
        // how many cloud effects the script holds (native logs any left when a save runs)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Clouds(int n);
        // harness: write a [Rings] switch into atlas.ini (0 Fog, 1 ImposterPager, 2 EdgeClouds); live within 200 ticks
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int IniSet(int which, int value);
        // SaveBracket gate: 0 allow, else the refusal code (travel = 1: logged only, the save runs); block source, -1 none
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern uint Gate(int travel);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int BlockSource();
        // docs/066 PX-1 ([Pixels] Table=1, Tick bit 16): one lot centre per call in whole metres, then the build (0 = built)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int PxLot(ulong lotId, int x, int z);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int PxBuild();
        // docs/066 PX-4: map view changed (1 open; Tick bit 64), may this kind of work start (1 camera, 2 speculative,
        // 3 fill), and the "not seen" marker pixels near a point (Tick bit 128) with their centres (axis 0 x, 1 z)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int PxView(int on);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int PxAsk(int kind);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int PxClouds(int x, int z, int max);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int PxCloudAt(int i, int axis);
        // docs/066 PX-3: born lots to page in this second for the map-to-live fill (0 = none running), and the nth in fill order
        // (paused = 1: speculative work is not allowed now, no fill lot)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int PxFillLots(int paused);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern ulong PxFillNext(int nth);
        // docs/066 review 2026-12-04, each pager update after Begin (whole metres): the camera position (PX-3 measures the
        // fog from the eye), a point a household-scope Sim is going to (PX-2 ring viewer only), a born lot Born holds back
        // after a failed page-in (not pending for PX-3); PxStale = 1: the window shifted, the table was dropped, feed again
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void PxEye(int x, int z);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void PxGoal(int x, int z);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void PxBackoff(ulong lotId);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int PxStale();
        // docs/022 §8.8.29 item 5 (Fog.cs): boot switch (0 FogStages, 1 CrossGate, 2 Prefetch); the clouded-lot table
        // (Begin, Lot per lot with 1 clouded / 2 a Sim waits, Commit); a producer's terrain mark; the marks taken this
        // update (FogTiles, then FogTileAt i: 0 tx, 1 tz, 2 pending, 3 terrain ms, 4 routing ms); prefetch's next terrain tile
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int FogSwitch(int which);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void FogBegin();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int FogLot(uint lo, uint hi, int state);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int FogCommit();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void FogMark(int tx, int tz, int pending, int terrainMs, int routingMs);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int FogTiles();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int FogTileAt(int i, int what);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void FogNext(int ok, int tx, int tz);
        // [Rebase] StripPrebuild (docs/022 §8.8.41): this update's viewer points go to the strip direction pick (read only)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void StripView();
    }

    public class RingsTask : Task
    {
        const int kPagerEvery = 30;   // sim ticks between pager updates
        static RingsTask sInstance;
        bool mRunning = true;
        public static bool Running { get { return sInstance != null; } }  // the fallback start asks (docs/052 §4.1)

        public static void Start()
        {
            Halt();
            int live;
            if (!AtlasNative.Decided("rings", AtlasNative.kRings, Start)) return; // not known yet (docs/031 §16.2): retried
            if (!AtlasNative.Has(AtlasNative.kRings)) return; // never call a missing internal call (AtlasNative.cs)
            try { live = RingsNative.Tick(); } catch (Exception) { return; } // native half absent or every switch off
            if (live == 0) return;
            Rings.CloudsClear(null);
            Fog.WorldStart();
            Fog.BootLate();   // normally in at world load start (Instantiator); here as the fallback start
            try { RingsNative.WorldStart(); } catch (Exception e) { Rings.Fault("world-start", e); }
            if ((live & 4) != 0) Rings.RegisterGate();
            Rings.MapViewReset();
            if ((live & 16) != 0) Rings.PixelsBuild();
            sInstance = new RingsTask();
            Simulator.AddObject(sInstance);
            Rings.Say("atlas:rings script ready (" + Rings.kBuild + ") live=" + live);
        }

        public static void Halt()
        {
            if (sInstance != null) { sInstance.mRunning = false; sInstance = null; }
        }

        public static void Quit()
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return; // never call a missing internal call (icall-guard-check)
            bool was = sInstance != null;
            Halt();
            if (!was) return;
            try { Rings.CloudsClear("world-quit"); } catch (Exception) { }
            try { Fog.Quit(); } catch (Exception) { }
            try { RingsNative.Quit(); } catch (Exception) { }
        }

        public override void Simulate()
        {
            int n = 0;
            while (mRunning)
            {
                int live = 0;
                try { live = RingsNative.Tick(); }
                catch (Exception e) { Rings.Fault("tick", e); }
                Rings.EveryTick();
                if ((live & 64) != 0) Rings.MapViewEdge();   // docs/066 PX-4: the hold follows the map view at once
                if (++n % kPagerEvery == 0)
                {
                    if ((live & 16) != 0) Rings.PixelsStale();   // docs/066 PX-1: a window shift moved every lot: the table is built again
                    if ((live & (2 | 32 | 2048)) != 0) Rings.PagerUpdate(live);   // 32: docs/066 PX-2 / PX-4 read the same viewer points; 2048: StripPrebuild
                    Rings.CloudsUpdate(live);
                    Fog.Update(live);          // docs/022 §8.8.29 item 5: stages, clouded table, prefetch plan
                    Fog.CloudsUpdate(live);
                }
                Simulator.Sleep(1);
            }
            Simulator.DestroyObject(ObjectId);
        }
    }

    public static class Rings
    {
        public const string kBuild = "rings-8"; // read back by the queue
        internal const int kOk = 0, kNotLive = 1, kMapView = 2, kNoHousehold = 3, kSave = 4, kTravel = 7;
        static int sFaults;
        static bool sPagerOff;

        public static void Say(string line)
        {
            if (AtlasNative.Has(AtlasNative.kRings)) { try { RingsNative.Say(line); } catch (Exception) { } }
        }

        public static void Fault(string step, Exception e)
        {
            if (++sFaults <= 3) Say("atlas:rings FAULT step=" + step + " " + e.GetType().Name + ": " + e.Message);
            if (sFaults == 3) { sPagerOff = true; Say("atlas:rings FAULT three script faults: pager updates off for the session (veto lifted)"); if (AtlasNative.Has(AtlasNative.kRings)) { try { RingsNative.Commit(kNotLive); } catch (Exception) { } } }
        }

        static bool SaveInProgress()
        {
            try { return Sims3.Gameplay.UI.Responder.Instance.OptionsModel.SaveGameInProgress; } catch (Exception) { return true; }
        }

        internal static int LiftWhy(Household hh)
        {
            if (GameStates.IsTravelling) return kTravel;
            if (!GameStates.IsLiveState) return kNotLive;
            if (SaveInProgress()) return kSave;
            if (CameraController.IsMapViewModeEnabled()) return kMapView;
            if (hh == null) return kNoHousehold;
            return kOk;
        }

        static readonly string[] kRefuseWhy = { "the paged-lot world is damaged", "a lot page-out is still open", "a lot load is still releasing", "a test block is on", "too many paged lots to hold their pictures", "a world move (rebase) may have damaged the world" };

        // every sim tick: clouds go before a save writes anything; a save the native backstop refused tells the player
        public static void EveryTick()
        {
            try
            {
                if (sClouds.Count > 0 && SaveInProgress()) CloudsClear("save");
                if (Fog.CloudCount > 0 && SaveInProgress()) Fog.CloudsClear("save");
                int src = RingsNative.Refused();
                if (src >= 0) Notify(src, "backstop");
            }
            catch (Exception e) { Fault("every-tick", e); }
        }

        static void Notify(int src, string by)
        {
            string why = src >= 0 && src < kRefuseWhy.Length ? kRefuseWhy[src] : "source " + src;
            Say("atlas:saveguard notify src=" + src + " by=" + by + " shown");
            Sims3.UI.StyledNotification.Show(new Sims3.UI.StyledNotification.Format("Boundless Atlas refused this save: " + why + ". Your last save is intact. Quit to the menu and load it, or try again later.", Sims3.UI.StyledNotification.NotificationStyle.kSystemMessage));
        }

        // [PagedLots] SaveGuard=1: the save-block check runs as a SaveBracket gate (order 10), before loader A's drain and
        // freeze's release; 0x742A50 stays in as the native backstop. The gate owner notifies the player.
        static bool sGate;
        internal static void RegisterGate()
        {
            if (sGate) return;
            sGate = true;
            string why = SaveBracket.RegisterGate("rings", 10, delegate(string kind, LoadSaveFileInfo info, bool travelling)
            {
                bool travel = kind == "travel-save";
                int src = RingsNative.BlockSource();
                uint code = RingsNative.Gate(travel ? 1 : 0);
                if (code != 0 && !travel) { try { Notify(src, "gate"); } catch (Exception e) { Fault("gate-notify", e); } }
                return code;
            });
            if (why != null) Say("atlas:saveguard gate not active: " + why + " (the native backstop still refuses)");
        }

        static void Viewer(Vector3 p) { if (!AtlasNative.Has(AtlasNative.kRings)) return; RingsNative.Viewer((int)Math.Floor(p.x), (int)Math.Floor(p.z)); }

        // viewer points: camera target, selected Sim, household Sims, Sims of unknown scope. The camera target stays first:
        // docs/066 PX-3 (rings.cpp PxFillTick) takes viewer 0 as the camera and the rest as the TTV-0 Sims
        internal static List<Vector3> Viewers(Household hh, List<Sim> sims)
        {
            List<Vector3> v = new List<Vector3>();
            v.Add(CameraController.GetTarget());
            if (Sim.ActiveActor != null) { v.Add(Sim.ActiveActor.Position); sims.Add(Sim.ActiveActor); }
            foreach (Sim s in hh.AllActors) if (s != null) { v.Add(s.Position); sims.Add(s); }
            foreach (Sim s in Sims3.Gameplay.Queries.GetObjects<Sim>())
                if (s != null && (s.SimDescription == null || s.Household == null)) { v.Add(s.Position); sims.Add(s); } // unknown scope counts as household
            foreach (Sim s in sims) HouseboatGuard.AddShown(s, v);   // HB-0 (docs/057): a Sim on a houseboat also views from its boat
            return v;
        }

        static void Exempt(Dictionary<ulong, bool> ids, Lot lot) { if (lot != null) ids[lot.LotId] = true; }

        // lots a household, selected or unknown-scope Sim stands on, lives on, targets or routes to, and the household's
        // own lots. Throws when a Sim cannot be read: the caller lifts the veto (unknown counts as household).
        static Dictionary<ulong, bool> ExemptLots(Household hh, List<Sim> sims)
        {
            Dictionary<ulong, bool> ids = new Dictionary<ulong, bool>();
            Exempt(ids, LotManager.ActiveLot);
            Exempt(ids, hh.LotHome);
            if (hh.RealEstateManager != null)
                foreach (Sims3.UI.IPropertyData p in hh.RealEstateManager.AllProperties) ids[p.LotId] = true;
            foreach (Sim s in sims)
            {
                if (s.HasBeenDestroyed) continue;
                Exempt(ids, s.LotCurrent);
                List<Lot> hullLots = new List<Lot>();   // HB-0: the lot under its boat and the boat's port
                HouseboatGuard.HullLots(s, hullLots);
                foreach (Lot l in hullLots) Exempt(ids, l);
                Exempt(ids, s.LotHome);
                InteractionInstance head = s.InteractionQueue == null ? null : s.InteractionQueue.GetHeadInteraction();
                GameObject t = head == null ? null : head.Target as GameObject;
                if (t != null && !t.HasBeenDestroyed) Exempt(ids, t.LotCurrent);
                Route r = s.SimRoutingComponent == null ? null : s.SimRoutingComponent.GetCurrentRoute();
                Vector3 dest;
                if (r != null && r.GetDestPoint(out dest)) Exempt(ids, LotManager.GetLotAtPoint(dest));
            }
            return ids;
        }

        // live bit 2: the imposter pager (lots and exemptions); bit 32: pixel rings (viewer points only)
        public static void PagerUpdate(int live)
        {
            if (sPagerOff) return;
            try
            {
                Household hh = Household.ActiveHousehold;
                int why = LiftWhy(hh);
                bool pager = (live & 2) != 0;
                List<Sim> sims = new List<Sim>();
                List<Vector3> views = why == kOk ? Viewers(hh, sims) : null;
                Dictionary<ulong, bool> exempt = why == kOk && pager ? ExemptLots(hh, sims) : null;
                RingsNative.Begin();
                if (why == kOk)
                {
                    foreach (Vector3 p in views) Viewer(p);
                    if ((live & 32) != 0) PixelViews(sims);
                    if (pager) foreach (object o in LotManager.AllLots)
                    {
                        Lot lot = o as Lot;
                        if (lot == null || lot.IsWorldLot) continue;
                        Vector3 c = lot.GetCenterPosition();
                        RingsNative.Lot(lot.LotId, (int)Math.Floor(c.x), (int)Math.Floor(c.z), exempt.ContainsKey(lot.LotId) ? 1 : 0);
                    }
                }
                if ((live & (2 | 32)) != 0) RingsNative.Commit(why);   // 2048 alone ([Rebase] StripPrebuild): viewer points only, no pager commit
                if ((live & 2048) != 0) RingsNative.StripView();
            }
            catch (Exception e)
            {
                Fault("pager", e);
                try { RingsNative.Commit(kNotLive); } catch (Exception) { } // nothing vetoed on a half-read update
            }
        }

        // docs/066 review 2026-12-04: what only the pixel half reads each update. The camera position: the fog is measured
        // from the eye. Where each household-scope Sim is going: its route's end, and the end of a route the crossing gate
        // holds at the edge (Fog.Hold: not started, so not the current route). These are ring viewers only, so a
        // destination is R0 before the Sim arrives; the pager, the strip pick, "seen" and the fill head do not read them.
        // The born lots Born holds back after a failed page-in: not pending for the fill or its fog.
        static void PixelViews(List<Sim> sims)
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return; // never call a missing internal call (icall-guard-check)
            try
            {
                Vector3 eye = CameraController.GetPosition();
                RingsNative.PxEye((int)Math.Floor(eye.x), (int)Math.Floor(eye.z));
                foreach (Sim s in sims)
                {
                    if (s.HasBeenDestroyed) continue;
                    Route r = s.SimRoutingComponent == null ? null : s.SimRoutingComponent.GetCurrentRoute();
                    Vector3 dest;
                    if (r != null && r.GetDestPoint(out dest)) RingsNative.PxGoal((int)Math.Floor(dest.x), (int)Math.Floor(dest.z));
                }
                Fog.HeldGoals();
                Born.BackedOffFeed();
            }
            catch (Exception e) { Fault("pixel-views", e); }   // the update goes on with the standing viewers
        }

        // docs/066 PX-1: a window shift (docs/022) moved every lot; the native half drops the table, the lots go in again.
        // Not while the slide runs (the lots are still moving): the native half rates nothing on a stale table meanwhile.
        internal static void PixelsStale()
        {
            if (!AtlasNative.Has(AtlasNative.kRings) || Rebase.Busy) return; // never call a missing internal call (icall-guard-check)
            try { if (RingsNative.PxStale() != 0) PixelsBuild(); } catch (Exception e) { Fault("pixels-stale", e); }
        }

        // docs/066 PX-1: the pixel table from every lot's centre, once per world load and after a window shift (the same
        // lot walk as the pager)
        internal static void PixelsBuild()
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return; // never call a missing internal call (icall-guard-check)
            try
            {
                foreach (object o in LotManager.AllLots)
                {
                    Lot lot = o as Lot;
                    if (lot == null || lot.IsWorldLot) continue;
                    Vector3 c = lot.GetCenterPosition();
                    RingsNative.PxLot(lot.LotId, (int)Math.Floor(c.x), (int)Math.Floor(c.z));
                }
                RingsNative.PxBuild();
            }
            catch (Exception e) { Fault("pixels-build", e); }
        }

        // docs/066 PX-4: kinds of work the map view hold may hold (native kPxWork*)
        internal const int kWorkCamera = 1, kWorkSpeculative = 2, kWorkFill = 3;
        static bool sMapView;

        internal static void MapViewReset() { sMapView = false; }

        // [Pixels] MapHold: tells the native half each change of the map view
        internal static void MapViewEdge()
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return; // never call a missing internal call (icall-guard-check)
            try
            {
                bool on = CameraController.IsMapViewModeEnabled();
                if (on == sMapView) return;
                sMapView = on;
                RingsNative.PxView(on ? 1 : 0);
            }
            catch (Exception e) { Fault("map-view", e); }
        }

        // [Pixels] Fill: lots Born may page in this second for the fill, 0 when none runs or speculative work is not
        // allowed (paused: no sim-state work in a pause, as the docs/050 queue); the nth lot in fill order
        internal static int FillLots(bool allowed)
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return 0; // never call a missing internal call (icall-guard-check)
            try { return RingsNative.PxFillLots(allowed ? 0 : 1); } catch (Exception) { return 0; }
        }
        internal static ulong FillNext(int nth)
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return 0; // never call a missing internal call (icall-guard-check)
            try { return RingsNative.PxFillNext(nth); } catch (Exception) { return 0; }
        }

        // false while the map view hold holds this kind of work; true when the hold is off or not built
        internal static bool PxAsk(int kind)
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return true; // never call a missing internal call (icall-guard-check)
            try { return RingsNative.PxAsk(kind) != 0; } catch (Exception) { return true; }
        }

        // ---- EdgeClouds: Island Paradise's hidden-island cloud effect along the D1 / D0 border around the camera ----
        static readonly List<VisualEffect> sClouds = new List<VisualEffect>();
        static int sCloudX = int.MinValue, sCloudZ;
        static string sCloudName;
        static bool sCloudNameRead, sCloudMap;   // sCloudMap: the clouds out are the PX-4 "not seen" marker

        internal static int EdgeCount { get { return sClouds.Count; } }
        // the cloud effect's name, read once (null: Island Paradise tuning absent)
        internal static string EffectName()
        {
            if (!sCloudNameRead)
            {
                sCloudNameRead = true; sCloudName = CloudName();
                Say(sCloudName == null ? "atlas:clouds SKIP no effect name (UnchartedIslandMarker.kEffectNames empty: Island Paradise tuning absent)" : "atlas:clouds effect=" + sCloudName);
            }
            return sCloudName;
        }

        static string CloudName()
        {
            Type t = null;
            foreach (System.Reflection.Assembly a in AppDomain.CurrentDomain.GetAssemblies())
                if ((t = a.GetType("Sims3.Gameplay.Objects.Island.UnchartedIslandMarker")) != null) break;
            System.Reflection.FieldInfo f = t == null ? null : t.GetField("kEffectNames", System.Reflection.BindingFlags.Static | System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Public);
            string[] names = f == null ? null : f.GetValue(null) as string[];
            return names != null && names.Length > 0 && !string.IsNullOrEmpty(names[0]) ? names[0] : null;
        }

        public static void CloudsClear(string why)
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return; // never call a missing internal call (icall-guard-check)
            int n = sClouds.Count;
            foreach (VisualEffect e in sClouds)
                try { e.Stop(VisualEffect.TransitionType.HardTransition); e.Dispose(); } catch (Exception) { }
            sClouds.Clear();
            sCloudX = int.MinValue;
            try { RingsNative.Clouds(Fog.CloudCount); } catch (Exception) { }
            if (n > 0 && why != null) Say("atlas:clouds cleared n=" + n + " why=" + why);
        }

        // live bit 8: EdgeClouds in live mode; bit 128: the docs/066 PX-4 "not seen" marker in map view
        public static void CloudsUpdate(int live)
        {
            bool edge = (live & 8) != 0, marker = (live & 128) != 0;
            if (!edge && !marker) { CloudsClear("switch-off"); return; }
            try
            {
                int why = LiftWhy(Household.ActiveHousehold);
                bool map = marker && why == kMapView;
                if (!map && !edge) { CloudsClear("map-closed"); return; }
                if (!map && why != kOk && why != kNoHousehold) { CloudsClear("lifted-" + why); return; }
                if (EffectName() == null) return;
                int sq = RingsNative.SquareM(), d1 = RingsNative.D1Rings(), max = RingsNative.MaxClouds();
                Vector3 c = CameraController.GetTarget();
                int sx = (int)Math.Floor(c.x / sq), sz = (int)Math.Floor(c.z / sq);
                if (sx == sCloudX && sz == sCloudZ && map == sCloudMap) return;
                CloudsClear(null);
                if (map)
                {
                    int m = RingsNative.PxClouds((int)Math.Floor(c.x), (int)Math.Floor(c.z), max);
                    for (int i = 0; i < m; i++)
                    {
                        float mx = RingsNative.PxCloudAt(i, 0), mz = RingsNative.PxCloudAt(i, 1);
                        VisualEffect me = VisualEffect.Create(sCloudName);
                        if (me == null) continue;
                        me.SetPosAndOrient(new Vector3(mx, World.GetTerrainHeight(mx, mz), mz), Vector3.UnitX, Vector3.UnitY);
                        me.Start();
                        sClouds.Add(me);
                    }
                    sCloudX = sx; sCloudZ = sz; sCloudMap = true;
                    RingsNative.Clouds(sClouds.Count + Fog.CloudCount);
                    Say("atlas:clouds not-seen placed n=" + sClouds.Count + " of " + m + " square=" + sx + "," + sz + " cap=" + max);
                    return;
                }
                // the border of the D1 box (squares sx - d1 .. sx + d1), MaxClouds points spaced evenly along it, inside the world
                float x0 = (sx - d1) * sq, x1 = (sx + d1 + 1) * sq, z0 = (sz - d1) * sq, z1 = (sz + d1 + 1) * sq;
                float w = x1 - x0, h = z1 - z0, step = 2 * (w + h) / max;
                int bx0 = RingsNative.Bound(0), bz0 = RingsNative.Bound(1), bx1 = RingsNative.Bound(2), bz1 = RingsNative.Bound(3);
                // shortcut: viewer squares are read when the camera changes square only; a Sim walking into the border later
                // keeps its clouds until the next camera square change
                List<int> vsq = new List<int>();
                Household hh = Household.ActiveHousehold;
                if (hh != null)
                    foreach (Vector3 p in Viewers(hh, new List<Sim>())) { vsq.Add((int)Math.Floor(p.x / sq)); vsq.Add((int)Math.Floor(p.z / sq)); }
                for (int i = 0; i < max; i++)
                {
                    float d = i * step, x, z;
                    if (d < w) { x = x0 + d; z = z0; }
                    else if (d < w + h) { x = x1; z = z0 + d - w; }
                    else if (d < 2 * w + h) { x = x1 - (d - w - h); z = z1; }
                    else { x = x0; z = z1 - (d - 2 * w - h); }
                    if (x < bx0 || z < bz0 || x > bx1 || z > bz1) continue; // the world ends before the border there
                    if (InsideD1(vsq, x, z, sq, d1)) continue;                 // inside another viewer's D1 box: no fog there
                    VisualEffect e = VisualEffect.Create(sCloudName);
                    if (e == null) continue;
                    e.SetPosAndOrient(new Vector3(x, World.GetTerrainHeight(x, z), z), Vector3.UnitX, Vector3.UnitY);
                    e.Start();
                    sClouds.Add(e);
                }
                sCloudX = sx; sCloudZ = sz; sCloudMap = false;
                RingsNative.Clouds(sClouds.Count + Fog.CloudCount);
                Say("atlas:clouds placed n=" + sClouds.Count + " square=" + sx + "," + sz + " cap=" + max);
            }
            catch (Exception e) { Fault("clouds", e); CloudsClear("fault"); }
        }

        // strictly inside a viewer's D1 box (squares v - d1 .. v + d1); a point on the camera's own border is not inside
        static bool InsideD1(List<int> vsq, float x, float z, int sq, int d1)
        {
            for (int i = 0; i + 1 < vsq.Count; i += 2)
                if (x > (vsq[i] - d1) * sq && x < (vsq[i] + d1 + 1) * sq && z > (vsq[i + 1] - d1) * sq && z < (vsq[i + 1] + d1 + 1) * sq) return true;
            return false;
        }

        // PagedLots: the session is damaged (source 0); harness: TestBlock (source 3)
        public static void SaveBlock(int source, string why)
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return; // never call a missing internal call (icall-guard-check)
            try { RingsNative.SaveBlock(source, why); } catch (Exception) { }
        }

        // PagedLots after a page-in: a RegenImposter that was blocked while the lot was paged runs now, as EA's callers do it
        public static void RegenAfterPageIn(ulong lotId)
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) { Say("atlas:rings regen after page-in skipped: " + AtlasNative.Missing(AtlasNative.kRings)); return; } // never call a missing internal call (icall-guard-check)
            try
            {
                if (RingsNative.RegenOwed(lotId) == 0) return;
                World.RegenImposter(lotId);
                World.SetImposterMode(false);
            }
            catch (Exception e) { Fault("regen-after-page-in", e); }
        }

        // ---- harness entry points (reflect_call) ----

        // counters, and one summary line in atlas.log
        public static Dictionary<string, object> Status()
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) { Dictionary<string, object> off = new Dictionary<string, object>(); off["ok"] = false; off["error"] = AtlasNative.Missing(AtlasNative.kRings); return off; } // never call a missing internal call (icall-guard-check)
            Dictionary<string, object> r = new Dictionary<string, object>();
            string[] names = { "fogApplies", "fogReapplies", "fogRestores", "vetoes", "drops", "shown", "refused", "allowed", "regenBlocked", "dirtyHeld", "faults", "quiet" };
            try
            {
                for (int i = 0; i < names.Length; i++) r[names[i]] = RingsNative.Count(i);
                r["d0"] = RingsNative.Count(100);
                r["live"] = RingsNative.Tick();
                r["scriptFaults"] = sFaults;
                RingsNative.Summary("status");
                r["ok"] = true;
            }
            catch (Exception e) { r["ok"] = false; r["error"] = e.GetType().Name; }
            return r;
        }

        // a save block set by the test (source harness-test): the next normal save is refused while it is on
        public static string TestBlock(bool on)
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return "skipped: " + AtlasNative.Missing(AtlasNative.kRings); // never call a missing internal call (icall-guard-check)
            RingsNative.SaveBlock(3, on ? "harness test block" : null);
            return on ? "blocked" : "cleared";
        }

        // harness switch-off step: 0 Fog, 1 ImposterPager, 2 EdgeClouds, 3 FogStages, 4 CrossGate, 5 Prefetch
        public static string IniSet(int which, int value)
        {
            if (!AtlasNative.Has(AtlasNative.kRings)) return "skipped: " + AtlasNative.Missing(AtlasNative.kRings); // never call a missing internal call (icall-guard-check)
            return RingsNative.IniSet(which, value) == 1 ? "written" : "failed";
        }

        // harness reload check: cloud effects held by the script (0 after a reload) and lots vetoed now
        public static Dictionary<string, object> Leftovers()
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            r["clouds"] = sClouds.Count;
            if (!AtlasNative.Has(AtlasNative.kRings)) r["error"] = "not registered";
            else try { r["d0"] = RingsNative.Count(100); r["shown"] = RingsNative.Count(5); } catch (Exception e) { r["error"] = e.GetType().Name; }
            return r;
        }
    }
}
