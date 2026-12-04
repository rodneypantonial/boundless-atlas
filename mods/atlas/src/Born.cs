// Born paged, script half (docs/036 BP-1 and BP-2; native half native/atlas/born.inl). Idle unless atlas.asi runs
// with [PagedLots] Probe=1 and BornPaged=1 (Native.BornCount() is then 0 or more).
//
// - "born mark <n>" (harness or people, in a session loaded from the world file): writes the skip list for the next
//   world-file load of this world: up to n community lots, farthest from the camera first, that pass P1's Refusal
//   (no household lives there, no household property, no Sim on or near, no rabbit hole, urnstone or houseboat,
//   only EA gameplay classes) and are not of a purchasable venue type (real estate prices a lot by its contents).
//   Residential lots are never listed: story progression moves families into vacant homes and NPC residents need
//   their home. Pinned (never listed, docs/038 §5 and §2.2): a lot holding a class whose world-start fixup walks every
//   lot or object once (PinClasses) or an object with world-builder data (IHasWorldBuilderData), a lot with a tomb
//   room manager, an apartment or buildable shell. Never in a future world (IsFutureWorld). Each line carries the
//   lot's vanilla object count, class census and lot worth for the page-in check.
// - Edit Town and build / buy / blueprint mode: every born lot is paged in at once, household or not; the lots are
//   locked against Edit Town edits (EA's own lot lock, BuildBuyEnabledOnLot) until their page-in is over.
// - Once a second in live mode with a known household: a born lot that the household or selected Sim nears or refers
//   to, that becomes active, owned or a home, that any Sim stands on, or that the camera nears, is paged in from the
//   world file (one per second through loader A's dispatch). A failed page-in backs off per lot (5 s doubling to
//   5 min), is logged once per lot and code, and after 3 failures for a household reason shows one notice.
// - After a page-in the lot's cached values are recomputed (virtual resident slots, cost through World.GetLotWorth,
//   purchasable venue, buildable shells, lot metrics, object caches).
// - Saves: a gate (order 35) refuses a normal save while a born page-in is in flight (a travel save drains through
//   loader A's handler) and captures the save's id and clock; the Pre handler writes the manifest to a temp file, the
//   Post handler commits it when the save succeeded. A load from a save reads the manifest of its game and clock time;
//   none = the lots stay empty, one notice.
// - "born in <lot|all>", "born recheck <lot|auto>", "born status", "born fail <n>", "born clean", "born visit [lot]":
//   harness commands.
using System;
using System.Collections.Generic;
using Sims3.Gameplay;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.RealEstate;
using Sims3.Gameplay.Utilities;
using Sims3.Gameplay.WorldBuilderUtil;
using Sims3.SimIFace;

namespace Atlas
{
    public static class Born
    {
        static bool sHooked, sNotified, sManifestNotified;
        static long sSaveTicks;
        static string sSaveId = "";
        static ulong sNextUs, sFailLot;   // sFailLot: the lot "born fail" armed; "born visit" goes there
        // F17 (G-638): world quits so far; a page-in loop that yields (Simulator.Sleep) checks it every pass, and after a quit
        // aborts loader A and writes no lot field (BornQuit zeroed the native set, the lots are going)
        static int sQuitEpoch;

        class Fail { public int n, lastRc; public ulong next; public bool noticed; }
        static readonly Dictionary<ulong, Fail> sFails = new Dictionary<ulong, Fail>();

        static void Say(string line) { PagedLots.Say(line); }
        static int Count() { if (!AtlasNative.Has(AtlasNative.kBorn)) return -1; try { return Native.BornCount(); } catch (Exception) { return -1; } } // never call a missing internal call (AtlasNative.cs)
        static void Notice(string text)
        {
            try { Sims3.UI.StyledNotification.Show(new Sims3.UI.StyledNotification.Format(text, Sims3.UI.StyledNotification.NotificationStyle.kSystemMessage)); } catch (Exception) { }
        }

        // docs/038 §5: classes with a post-world-load fixup that never runs for an object created later (type or base)
        static readonly Dictionary<string, bool> PinClasses = new Dictionary<string, bool>();
        static Born()
        {
            foreach (string c in new string[] { "Bed", "Crib", "Counter", "BarProfessional", "PoolBar", "DigitalFishTank", "FishTank",
                "HoloGraphicPlantObject", "StereoCommunity", "TV", "HorseJump", "MinorPetBirdLarge", "BuffetTable", "TimePortal",
                "VelvetRopes", "ClothingPedestal", "KeystonePanel", "TombRoomMarker", "ObjectSpawner", "Mailbox", "BuyModeSuite",
                "SeasonalLotMarker", "TreasureSpawnPoint", "TubeElevator", "ElevatorInterior", "Scrap", "BikeRack", "MooringPost",
                "ParkingSpace", "Vehicle", "PublicRoomMarker", "BuildableShell" }) PinClasses[c] = true;
        }

        // null = the lot may be skipped; else the reason it is pinned
        internal static string Pin(Lot lot)
        {
            if (lot.TombRoomManager != null) return "tomb room manager";
            if (lot.HasVirtualResidentialSlots || lot.IsApartmentLot) return "apartment shell";
            int n = Native.LotCount(lot.LotId);
            for (int i = 0; i < n; i++)
            {
                IScriptProxy p = Simulator.GetProxy(new ObjectGuid(Native.LotObject(lot.LotId, i)));
                object o = p == null ? null : p.Target;
                if (o is IHasWorldBuilderData) return "world builder data";
                for (Type t = o == null ? null : o.GetType(); t != null && t != typeof(object); t = t.BaseType)
                    if (PinClasses.ContainsKey(t.Name)) return "world-start fixup class " + t.Name;
            }
            return null;
        }

        // recompute what the empty lot cached (docs/038: cost, purchasable venue, shells; virtual resident slots)
        static void Recompute(ulong id)
        {
            Lot lot = PagedLots.Find(id);
            if (lot == null) return;
            try { lot.UpdateVirtualResidentialSlots(); lot.UpdateCachedValues(true); lot.MakeLotMetricsDirty(); lot.RefreshObjectCaches(); }
            catch (Exception e) { Say("atlas:born recompute lot=0x" + id.ToString("X16") + " threw " + e.GetType().Name); }
        }

        // the class census of a lot: count and FNV-1a over the sorted class names (ids differ between new games)
        static uint ClassCensus(ulong lotId, out int count)
        {
            List<string> lines = new List<string>();
            foreach (string l in PagedLots.Census(lotId, null)) lines.Add(l.Substring(17));
            lines.Sort(string.CompareOrdinal);
            count = lines.Count;
            return PagedLots.Hash(lines);
        }

        static string SaveId()
        {
            try { using (LoadSaveFileInfo info = LoadSaveManager.GetCurrentSaveGameInfo()) return info != null ? info.ID ?? "" : ""; } catch (Exception) { return ""; }
        }
        static string WorldName() { return GameUtils.GetCurrentWorld().ToString(); }

        public static void WorldLoaded()
        {
            if (!AtlasNative.Has(AtlasNative.kBorn))
            {   // never call a missing internal call (icall-guard-check); BornPaged=1 without its calls: the gate refuses saves (G-686)
                if (!sHooked && AtlasNative.Wanted(AtlasNative.kBorn)) { sHooked = true; SaveBracket.RegisterGate("born", 35, Gate); }
                return;
            }
            int n = Count();
            if (n < 0) return;
            if (!sHooked)
            {
                sHooked = true;
                SaveBracket.RegisterGate("born", 35, Gate);
                SaveBracket.Register("born", 35, Pre, Post);
            }
            sFails.Clear(); sNextUs = 0;
            if (n == 0)
            {
                n = -3;
                try { n = Native.BornOpen(SaveId(), WorldName(), LoadSaveManager.GetCurrentGameGuid(), SimClock.CurrentTicks); } catch (Exception) { }
                if (n == -2 && !sNotified)
                {
                    sNotified = true;
                    Notice("Boundless Atlas: the page files of some far lots of this save are missing or the world file changed. Those lots stay empty.");
                    Say("atlas:born notify pages-missing shown");
                }
            }
            Say("atlas:born world-loaded lots=" + (n < 0 ? 0 : n) + " " + (n == -2 ? "pages missing" : n < 0 ? "no manifest read" : "empty born lots this session"));
            if (n > 0 && GameUtils.IsFutureWorld()) PageAll("future world");   // a future world is never skipped (docs/038 §2.2)
        }

        public static void WorldQuit()
        {
            sQuitEpoch++;
            sFails.Clear(); sFailLot = 0;
            Predict.WorldQuit();                     // docs/050: planner and read-ahead state go with the world
            if (!AtlasNative.Has(AtlasNative.kBorn)) return;
            try { int n = Native.BornQuit(); if (n > 0) Say("atlas:born world-quit lots=" + n + " empty born lots dropped from the session"); } catch (Exception) { }
        }

        static uint Gate(string kind, LoadSaveFileInfo info, bool travelling)
        {
            if (!AtlasNative.Has(AtlasNative.kBorn)) return Oop.UnregisteredGate("born", AtlasNative.kBorn, "[PagedLots] BornPaged", kind); // never call a missing internal call (icall-guard-check)
            sSaveTicks = SimClock.CurrentTicks;
            string id = null; try { id = info != null ? info.ID : null; } catch (Exception) { }
            sSaveId = string.IsNullOrEmpty(id) ? SaveId() : id;   // Save As: the new name, not the loaded one
            if (Native.BornGate() == 0) return 0;
            Say("atlas:born save-gate refuse kind=" + kind + " a born page-in is in flight");
            if (kind == "save") Notice("Boundless Atlas refused this save: a far lot is being loaded. Try again in a moment.");
            return SaveBracket.kRefuseCode;
        }

        static object Pre(string kind, bool travelling)
        {
            if (!AtlasNative.Has(AtlasNative.kBorn)) return null; // never call a missing internal call (icall-guard-check)
            int n = Native.BornSave(0, sSaveId, WorldName(), LoadSaveManager.GetCurrentGameGuid(), sSaveTicks);
            if (n < 0) ManifestFailed(kind);
            return null;
        }

        static void Post(object token, string kind, uint result)
        {
            if (!AtlasNative.Has(AtlasNative.kBorn)) return; // never call a missing internal call (icall-guard-check)
            int n = Native.BornSave(result == 0 ? 1 : 2, sSaveId, WorldName(), LoadSaveManager.GetCurrentGameGuid(), sSaveTicks);
            if (n < 0) ManifestFailed(kind);
            Say("atlas:born after-save kind=" + kind + " result=" + result + " lots=" + n + " clock=" + sSaveTicks.ToString("X16"));
        }

        static void ManifestFailed(string kind)
        {
            Say("atlas:born notify manifest-fail kind=" + kind);
            if (sManifestNotified) return;
            sManifestNotified = true;
            Notice("Boundless Atlas could not record the empty far lots of this save. When this save is loaded again those lots stay empty.");
        }

        // every poll loop: Edit Town and build mode at once, the approach rule once a second (Native.Micros)
        public static void Tick()
        {
            if (!AtlasNative.Has(AtlasNative.kBorn)) return; // never call a missing internal call (icall-guard-check)
            if (Count() <= 0 || GameStates.IsTravelling) return;
            if (Rebase.Busy) return;   // F4 (G-632): no page-in while a rebase command runs (its gate also refuses one in flight)
            if (GameStates.IsEditTownState) { PageAll("edit town"); return; }
            if (GameStates.IsBuildBuyLikeState) { PageAll("build mode"); return; }
            ulong now = Native.Micros();
            if (now < sNextUs) return;
            sNextUs = now + 1000000;
            if (!GameStates.IsLiveState || Household.ActiveHousehold == null || Sim.ActiveActor == null) return;
            float far = Native.FarM();
            Vector3 cam = CameraController.GetTarget();
            bool predict = Predict.On();                       // [Stream] Predict=1 (docs/050): reactive reasons in the planner's order
            if (predict && !Predict.Allowed()) predict = false;   // paused: the reactive rule only, no planning (F12)
            List<ulong> order = predict ? Predict.Plan(far) : null;
            int fillLots = Rings.FillLots(Predict.Allowed());  // docs/066 PX-3: a map-to-live fill runs: the camera's lots go in its order; not while paused
            int count = predict ? order.Count : Native.BornCount();
            string jwhy; ulong jump = Fog.QueueJump(out jwhy);   // docs/022 §8.8.29 7c: a lot a Sim waits to enter goes first
            if (jump != 0 && !BackedOff(jump, now))
            {
                int jep = sQuitEpoch, jrc; string jline = PageIn(jump, jwhy, out jrc);
                if (jep == sQuitEpoch) Failed(jump, jwhy, jrc, jline, now); else Say(jline);
                return;
            }
            for (int i = 0; i < count; i++)
            {
                ulong id = predict ? order[i] : Native.BornId(i);
                if (BackedOff(id, now)) continue;
                Lot lot = PagedLots.Find(id);
                string why;
                bool camNear = false;
                try
                {
                    why = lot == null ? null : PagedLots.HouseholdRefusal(lot) ?? PagedLots.HurryReason(lot, far) ?? (lot.GetSimsCount() != 0 ? "a Sim is on the lot" : null)
                        ?? ((camNear = PagedLots.Dist(cam, lot) < far) ? "camera near" : null);
                }
                catch (Exception e) { why = "check threw " + e.GetType().Name + " (unknown scope)"; }
                if (why == null) continue;
                if (camNear && (fillLots > 0 || !Rings.PxAsk(Rings.kWorkCamera))) continue;   // docs/066 PX-3 fill order; PX-4: no camera page-in in the map view hold
                if (predict) Predict.Reactive(id, why);
                int ep = sQuitEpoch, rc; string line = PageIn(id, why, out rc);
                if (ep == sQuitEpoch) Failed(id, why, rc, line, now); else Say(line);
                return;                              // one page-in per second
            }
            for (int done = 0, skip = 0; done < fillLots && skip < 8;)   // PX-3: FillLots lots in fill order, backed-off lots skipped
            {
                ulong f = Rings.FillNext(skip);
                if (f == 0) break;
                if (BackedOff(f, now)) { skip++; continue; }
                int fep = sQuitEpoch, frc; string fline = PageIn(f, "pixels fill", out frc);
                if (fep != sQuitEpoch) { Say(fline); return; }
                Failed(f, "pixels fill", frc, fline, now);
                done++;
                if (done == fillLots) return;
            }
            if (!Rings.PxAsk(Rings.kWorkSpeculative)) return;   // PX-4: the planner's and the prefetch queue wait; nothing is taken
            if (Predict.Allowed())                               // [Rings] Prefetch (Fog.cs): nearest pending lots, speculative
                for (int k = 0; k < 8; k++)
                {
                    ulong pf = Fog.PrefetchNext(k);
                    if (pf == 0) break;
                    if (BackedOff(pf, now)) continue;
                    Fog.Prefetched(pf);
                    int fep2 = sQuitEpoch, frc2; string fl2 = PageIn(pf, "predict fog prefetch", out frc2);
                    if (fep2 == sQuitEpoch) Failed(pf, "predict fog prefetch", frc2, fl2, now); else Say(fl2);
                    return;
                }
            if (!predict) return;   // PX-4: the planner's queue waits; nothing is taken from it
            string pwhy;
            ulong next = Predict.Next(out pwhy);       // no reactive reason: the planner's head lot, budgeted (speculative)
            if (next == 0 || BackedOff(next, now)) return;
            int pep = sQuitEpoch, prc; string pline = PageIn(next, pwhy, out prc);
            if (pep == sQuitEpoch) Failed(next, sInFlightWhy, prc, pline, now); else Say(pline);   // F17: after a quit, no fail record
        }

        static bool BackedOff(ulong id, ulong now) { Fail f; return sFails.TryGetValue(id, out f) && now < f.next; }

        // docs/066 PX-3 (Rings.PixelViews, each pager update): the lots backed off now are not pending for the fill or its fog
        internal static void BackedOffFeed()
        {
            if (!AtlasNative.Has(AtlasNative.kBorn) || !AtlasNative.Has(AtlasNative.kRings)) return; // never call a missing internal call (icall-guard-check)
            ulong now = Native.Micros();
            foreach (KeyValuePair<ulong, Fail> kv in sFails) if (now < kv.Value.next) RingsNative.PxBackoff(kv.Key);
        }

        // logs the page-in line once per lot and code; back-off 5 s doubling to 5 min; one notice after 3 household failures
        static void Failed(ulong id, string why, int rc, string line, ulong now)
        {
            Fail f;
            if (rc == 0) { sFails.Remove(id); Say(line); return; }
            if (!sFails.TryGetValue(id, out f)) { f = new Fail(); f.lastRc = int.MinValue; sFails[id] = f; }
            f.n++;
            f.next = now + (ulong)Math.Min(300000000.0, 5000000.0 * Math.Pow(2, Math.Min(f.n - 1, 6)));
            if (rc != f.lastRc) Say(line + " failures=" + f.n);
            f.lastRc = rc;
            bool household = PredictCore.HouseholdReason(why);
            if (f.n >= 3 && household && !f.noticed)
            {
                f.noticed = true;
                Say("atlas:born notify pagein-failing lot=0x" + id.ToString("X16") + " rc=" + rc + " why=" + why);
                Notice("Boundless Atlas could not load a far lot near your household. It stays empty for now; Atlas retries in a few minutes.");
            }
        }

        // every born lot, at once; locked against Edit Town edits until its page-in is over
        static void PageAll(string why)
        {
            if (!AtlasNative.Has(AtlasNative.kBorn)) return; // never call a missing internal call (icall-guard-check)
            List<ulong> ids = new List<ulong>();
            for (int i = 0; i < Native.BornCount(); i++) ids.Add(Native.BornId(i));
            ulong now = Native.Micros();
            Dictionary<Lot, bool> locks = new Dictionary<Lot, bool>();
            int ep = sQuitEpoch;
            try
            {
                foreach (ulong id in ids) { Lot l = PagedLots.Find(id); if (l != null && !locks.ContainsKey(l)) { locks[l] = l.BuildBuyEnabledOnLot; l.BuildBuyEnabledOnLot = false; } }
                foreach (ulong id in ids)
                {
                    if (BackedOff(id, now)) continue;
                    int rc; string line = PageIn(id, why, out rc);
                    if (ep != sQuitEpoch) { Say(line + " (world quit: PageAll stops)"); break; }
                    Failed(id, why, rc, line, now);
                    Lot l = PagedLots.Find(id);
                    bool v; if (l != null && locks.TryGetValue(l, out v)) { l.BuildBuyEnabledOnLot = v; locks.Remove(l); }
                }
            }
            finally { if (ep == sQuitEpoch) foreach (KeyValuePair<Lot, bool> kv in locks) kv.Key.BuildBuyEnabledOnLot = kv.Value; }   // after a quit: no lot writes
        }

        static string sInFlightWhy;
        static string PageIn(ulong id, string why, out int rc)
        {
            if (!AtlasNative.Has(AtlasNative.kBorn)) { rc = -40; return "born: page-in 0x" + id.ToString("X16") + " SKIP: " + AtlasNative.Missing(AtlasNative.kBorn); } // never call a missing internal call (icall-guard-check)
            double tickBase = 0;
            for (int i = 0; i < 5; i++) tickBase += PagedLots.Tick();
            tickBase /= 5;
            ulong t0 = Native.Micros();
            uint wantN = Native.BornExpect(id, 0), wantC = Native.BornExpect(id, 1), wantW = Native.BornExpect(id, 2);
            int count = 0, steps = 0, ep = sQuitEpoch; uint census = 0, worth = 0; bool ok = false, hurried = false;
            PredictCore.InFlight fl = Predict.On() ? new PredictCore.InFlight(why, 0) : null;
            rc = -40;
            try
            {
                rc = Native.BornBegin(id, LoadSaveManager.GetCurrentGameGuid(), WorldName(), (int)(tickBase * 1000), 0);
                while (rc == 1)
                {
                    Simulator.Sleep(0);
                    bool saving = false;
                    try { saving = Sims3.Gameplay.UI.Responder.Instance.OptionsModel.SaveGameInProgress; } catch (Exception) { saving = true; }
                    if (saving) Native.LoadAHurry("a save is starting");
                    else if (fl != null && !hurried)
                    {
                        double nowMs = (Native.Micros() - t0) / 1000.0;
                        Predict.Recheck(fl, id, nowMs);
                        if (Predict.Hurry(fl, nowMs)) { hurried = true; Native.LoadAHurry("predict: household wait"); }
                    }
                    if (!saving && !hurried && Fog.Hurry(id)) { hurried = true; Native.LoadAHurry("fog gate: household Sim held > 10 s"); }   // §8.8.29: top priority
                    if (ep != sQuitEpoch) { Native.LoadAAbort(); rc = -33; break; }   // F17: the world quit while we yielded
                    rc = Native.LoadAStep(); steps++;
                }
                if (rc == 0)
                {
                    Recompute(id);
                    census = ClassCensus(id, out count);
                    try { worth = (uint)World.GetLotWorth(id); } catch (Exception) { }
                    ok = count == wantN && census == wantC && worth == wantW;
                }
            }
            finally
            {
                if (fl != null) why = fl.Why;                  // promoted in place: the line and Failed see the household reason
                sInFlightWhy = why;
                if (rc == 1) { Native.LoadAAbort(); rc = -32; }
                if (ep == sQuitEpoch) count = Native.BornDone(id, rc, ok ? 1 : 0);   // after a quit the set is gone: nothing to record
            }
            string cmp = rc != 0 ? "none" : wantN == 0 ? "unknown" : ok ? "equal" : "differs";
            if (rc != 0 && rc != -7 && count > 0) PagedLots.Damage("born page-in " + rc + ": the lot is partly built");
            return "atlas:born pagein lot=0x" + id.ToString("X16") + " why=" + why + " rc=" + rc + " path=" + (Native.LoadAPath() == 2 ? "A" : "EA") + " ticks=" + steps
                + " ms=" + ((Native.Micros() - t0) / 1000.0).ToString("F1") + " objects=" + count + " vanilla=" + wantN + " worth=" + worth + " vanilla-worth=" + wantW
                + " census=" + cmp + (cmp == "differs" ? " (" + census.ToString("X8") + " vs " + wantC.ToString("X8") + ")" : "");
        }

        // harness commands; the result line starts "p1: RESULT PASS|FAIL|REFUSED"
        public static string Command(string[] w)
        {
            string r;
            string missing = AtlasNative.Missing(AtlasNative.kBorn);
            if (missing != null) return "p1: RESULT REFUSED born: " + missing;
            try { r = Run(w); }
            catch (MissingMethodException) { r = "REFUSED native probe absent"; }
            catch (Exception e) { r = "FAIL " + e.GetType().Name + ": " + e.Message; }
            return "p1: RESULT " + r;
        }

        // the empty born lot nearest the selected Sim
        static Lot Nearest()
        {
            Sim sim = Sim.ActiveActor; Lot lot = null; float best = float.MaxValue;
            if (sim == null) return null;
            for (int i = 0; i < Count(); i++) { Lot l = PagedLots.Find(Native.BornId(i)); float d = l == null ? float.MaxValue : PagedLots.Dist(sim.Position, l); if (d < best) { best = d; lot = l; } }
            return lot;
        }

        static ulong ParseId(string s) { return ulong.Parse(s.StartsWith("0x") ? s.Substring(2) : s, System.Globalization.NumberStyles.HexNumber); }

        static string Run(string[] w)
        {
            string op = w.Length > 1 ? w[1] : "status";
            if (op == "status") return (Count() < 0 ? "REFUSED born paged off" : "PASS born status lots " + Count());
            if (op == "fail")
            {
                // "born fail <lot|nearest> <n>": the next n page-ins of that one lot fail (nearest = the born lot nearest the
                // selected Sim); "born visit" without a lot then sends the Sim there
                if (w.Length < 4) return "FAIL born fail: born fail <lot|nearest> <n>";
                Lot lot = w[2] == "nearest" ? Nearest() : PagedLots.Find(ParseId(w[2]));
                if (lot == null) return "REFUSED born fail: no such born lot";
                int r = Native.BornMark(3, lot.LotId, uint.Parse(w[3]), 0, 0);
                if (r < 0) return "REFUSED born fail: lot 0x" + lot.LotId.ToString("X16") + " is not an empty born lot (" + r + ")";
                sFailLot = lot.LotId;
                return "PASS born fail armed " + r + " lot 0x" + lot.LotId.ToString("X16");
            }
            if (op == "clean") { int k = Native.BornMark(4, 0, 0, 0, 0); return k >= 0 ? "PASS born clean files " + k : "FAIL born clean " + k; }
            if (op == "visit")
            {
                // the harness's player action: the selected Sim visits a born lot (nearest, or the given one); the approach
                // rule must page it in before the Sim arrives
                Sim sim = Sim.ActiveActor;
                if (sim == null || Count() <= 0) return "REFUSED born visit: " + (sim == null ? "no selected Sim" : "no empty born lot");
                Lot lot;
                if (w.Length > 2) lot = PagedLots.Find(ParseId(w[2]));
                else if (sFailLot != 0 && Native.BornExpect(sFailLot, 0) != 0) lot = PagedLots.Find(sFailLot);   // the armed lot
                else lot = Nearest();
                if (lot == null) return "FAIL born visit: no such lot";
                bool q = sim.InteractionQueue.Add(VisitCommunityLot.Singleton.CreateInstance(lot, sim, new Sims3.Gameplay.Interactions.InteractionPriority(Sims3.Gameplay.Interactions.InteractionPriorityLevel.UserDirected), false, true));
                return (q ? "PASS born visit lot 0x" : "FAIL born visit not queued lot 0x") + lot.LotId.ToString("X16");
            }
            if (op == "mark")
            {
                if (GameUtils.IsFutureWorld()) return "REFUSED born mark: future world (docs/038 §2.2)";
                int want = w.Length > 2 ? int.Parse(w[2]) : 20;
                PagedLots.Scope s = PagedLots.BuildScope();
                List<KeyValuePair<float, Lot>> pick = new List<KeyValuePair<float, Lot>>();
                Dictionary<string, int> pins = new Dictionary<string, int>();
                int community = 0;
                Vector3 cam = CameraController.GetTarget();
                foreach (Lot lot in LotManager.AllLots)
                {
                    if (lot == null || lot.IsWorldLot || !lot.IsCommunityLot || lot.Household != null) continue;
                    if (RealEstateData.IsPurchasableType(lot.CommercialLotSubType)) continue;
                    if (PagedLots.Refusal(lot, s) != null) continue;
                    community++;
                    string pin = Pin(lot);
                    if (pin != null) { int k; pins.TryGetValue(pin, out k); pins[pin] = k + 1; continue; }
                    pick.Add(new KeyValuePair<float, Lot>(-PagedLots.Dist(cam, lot), lot));
                }
                pick.Sort(delegate(KeyValuePair<float, Lot> a, KeyValuePair<float, Lot> b) { return a.Key.CompareTo(b.Key); });
                // T8: what the pins cost (docs/038 §5), one line per reason
                foreach (KeyValuePair<string, int> kv in pins) Say("atlas:born pin-census " + kv.Key + " lots=" + kv.Value);
                Say("atlas:born pin-summary candidates=" + community + " pinned=" + (community - pick.Count) + " skippable=" + pick.Count);
                if (pick.Count == 0) return "REFUSED born mark: no lot passes the rules";
                if (Native.BornMark(0, pick[0].Value.LotId, 0, 0, 0) != 0) return "REFUSED born mark: this session was not loaded from the world file";
                int n = 0, objects = 0;
                foreach (KeyValuePair<float, Lot> p in pick)
                {
                    if (n >= want) break;
                    int c; uint h = ClassCensus(p.Value.LotId, out c);
                    if (c <= 0) continue;
                    Native.BornMark(1, p.Value.LotId, (uint)c, h, (uint)World.GetLotWorth(p.Value.LotId)); n++; objects += c;
                }
                int r = Native.BornMark(2, 0, 0, 0, 0);
                return r > 0 ? "PASS born mark lots " + r + " objects " + objects + " of " + pick.Count + " candidates" : "FAIL born mark write " + r;
            }
            if (op == "recheck")
            {
                // a lot that was never skipped through the same recompute and census: the recompute alone must not
                // change a lot. "auto" = the first community lot with no household that is not an empty born lot
                Lot lot = null;
                if (w.Length < 3 || w[2] == "auto")
                {
                    Dictionary<ulong, bool> empty = new Dictionary<ulong, bool>();
                    for (int i = 0; i < Count(); i++) empty[Native.BornId(i)] = true;
                    foreach (Lot l in LotManager.AllLots)
                        if (l != null && !l.IsWorldLot && l.IsCommunityLot && l.Household == null && !empty.ContainsKey(l.LotId) && Native.LotCount(l.LotId) > 0) { lot = l; break; }
                }
                else lot = PagedLots.Find(ParseId(w[2]));
                if (lot == null) return "FAIL born recheck: no such lot";
                int c0; uint h0 = ClassCensus(lot.LotId, out c0); int w0 = World.GetLotWorth(lot.LotId);
                Recompute(lot.LotId);
                int c1; uint h1 = ClassCensus(lot.LotId, out c1); int w1 = World.GetLotWorth(lot.LotId);
                string t = "born recheck lot 0x" + lot.LotId.ToString("X16") + " objects " + c1 + " worth " + w1;
                return (c0 == c1 && h0 == h1 && w0 == w1 ? "PASS " : "FAIL ") + t + (w0 != w1 ? " (worth before " + w0 + ")" : "");
            }
            if (op == "in")
            {
                if (Count() <= 0) return Count() < 0 ? "REFUSED born paged off" : "REFUSED born in: no empty born lot";
                List<ulong> ids = new List<ulong>();
                if (w.Length > 2 && w[2] != "all") ids.Add(ParseId(w[2]));
                else for (int i = 0; i < Native.BornCount(); i++) ids.Add(Native.BornId(i));
                int equal = 0, differ = 0, failed = 0;
                foreach (ulong id in ids)
                {
                    int rc; string line = PageIn(id, "command", out rc);
                    Say(line);
                    if (rc == 0 && line.Contains("census=equal")) equal++;
                    else if (rc == 0) differ++;
                    else failed++;
                }
                string tail = "born in lots " + ids.Count + " census equal " + equal + " differs " + differ + " failed " + failed;
                return (failed == 0 && differ == 0 ? "PASS " : "FAIL ") + tail;
            }
            return "FAIL unknown born command '" + op + "'";
        }
    }
}
