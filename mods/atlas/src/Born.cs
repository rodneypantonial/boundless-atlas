// Born paged, script half (docs/036 BP-1 and BP-2; native half native/atlas/born.inl). Idle unless atlas.asi runs
// with [PagedLots] Probe=1 and BornPaged=1 (Native.BornCount() is then 0 or more).
//
// - "born mark <n>" (harness or people, in a session loaded from the world file): writes the skip list for the next
//   world-file load of this world: up to n community lots, farthest from the camera first, that pass P1's Refusal
//   (no household lives there, no household property, no Sim on or near, no rabbit hole, urnstone or houseboat,
//   only EA gameplay classes) and are not of a purchasable venue type (real estate prices a lot by its contents).
//   Residential lots are never listed: story progression moves families into vacant homes and NPC residents need
//   their home. Pinned (never listed, docs/038 §5): a lot holding a class whose world-start fixup walks every lot or
//   object once (beds, counters, vehicles, parking, mailboxes, elevators, tomb objects, ...; PinClasses), a lot with a
//   tomb room manager, an apartment or buildable shell (cached flags that save wrong on an empty lot). Each line
//   carries the lot's vanilla object count, class census and lot worth for the page-in check (T9).
// - After a page-in the lot's cached values (cost through World.GetLotWorth, purchasable venue, buildable shells,
//   virtual resident slots) are recomputed; the empty lot cached and may have saved its land value only.
// - Every second in live mode with a known household: a born lot that the household or selected Sim nears or refers
//   to, that becomes active, owned or a home, or that any Sim stands on, is paged in from the world file (one per tick
//   through loader A's dispatch). Edit Town pages every born lot in. With no active household (a new game before the
//   pick) nothing pages and nothing of the household simulates; the rules start with the household.
// - Saves: a gate refuses a normal save while a born page-in is in flight (a travel save drains through loader A's
//   handler); after a save the native half writes the manifest of the lots still empty. A load from a save reads the
//   manifest of its game and clock time; none = the lots stay empty, one notice.
// - "born in <lot|all>", "born status": the harness's page-in and census check.
using System;
using System.Collections.Generic;
using Sims3.Gameplay;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.RealEstate;
using Sims3.Gameplay.Utilities;
using Sims3.SimIFace;

namespace Atlas
{
    public static class Born
    {
        static bool sHooked, sNotified;
        static long sSaveTicks;

        static void Say(string line) { PagedLots.Say(line); }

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
            try { lot.UpdateVirtualResidentialSlots(); lot.UpdateCachedValues(true); } catch (Exception e) { Say("atlas:born recompute lot=0x" + id.ToString("X16") + " threw " + e.GetType().Name); }
        }
        static int Count() { try { return Native.BornCount(); } catch (Exception) { return -1; } }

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
            int n = Count();
            if (n < 0) return;
            if (!sHooked)
            {
                sHooked = true;
                SaveBracket.RegisterGate("born", 30, Gate);
                SaveBracket.Register("born", 30, delegate(string kind, bool travelling) { return null; }, AfterSave);
            }
            if (n == 0)
            {
                n = -3;
                try { n = Native.BornOpen(SaveId(), WorldName(), LoadSaveManager.GetCurrentGameGuid(), SimClock.CurrentTicks); } catch (Exception) { }
                if (n == -2 && !sNotified)
                {
                    sNotified = true;
                    try { Sims3.UI.StyledNotification.Show(new Sims3.UI.StyledNotification.Format("Boundless Atlas: the page files of some far lots of this save are missing or the world file changed. Those lots stay empty.", Sims3.UI.StyledNotification.NotificationStyle.kSystemMessage)); } catch (Exception) { }
                    Say("atlas:born notify pages-missing shown");
                }
            }
            Say("atlas:born world-loaded lots=" + (n < 0 ? 0 : n) + " " + (n == -2 ? "pages missing" : n < 0 ? "no manifest read" : "empty born lots this session"));
        }

        public static void WorldQuit()
        {
            try { int n = Native.BornQuit(); if (n > 0) Say("atlas:born world-quit lots=" + n + " empty born lots dropped from the session"); } catch (Exception) { }
        }

        static uint Gate(string kind, LoadSaveFileInfo info, bool travelling)
        {
            sSaveTicks = SimClock.CurrentTicks;
            if (Native.BornGate() == 0) return 0;
            Say("atlas:born save-gate refuse kind=" + kind + " a born page-in is in flight");
            if (kind == "save") try { Sims3.UI.StyledNotification.Show(new Sims3.UI.StyledNotification.Format("Boundless Atlas refused this save: a far lot is being loaded. Try again in a moment.", Sims3.UI.StyledNotification.NotificationStyle.kSystemMessage)); } catch (Exception) { }
            return SaveBracket.kRefuseCode;
        }

        static void AfterSave(object token, string kind, uint result)
        {
            if (result != 0) { Say("atlas:born manifest-skip kind=" + kind + " save result " + result); return; }
            int n = Native.BornSave(SaveId(), WorldName(), LoadSaveManager.GetCurrentGameGuid(), sSaveTicks);
            Say("atlas:born after-save kind=" + kind + " lots=" + n + " clock=" + sSaveTicks.ToString("X16"));
        }

        // once a second from the poll task
        public static void Tick()
        {
            if (Count() <= 0 || GameStates.IsTravelling) return;
            if (Household.ActiveHousehold == null || Sim.ActiveActor == null) return;
            bool all = GameStates.IsEditTownState;
            if (!all && !GameStates.IsLiveState) return;
            float far = Native.FarM();
            for (int i = 0; i < Native.BornCount(); i++)
            {
                ulong id = Native.BornId(i);
                Lot lot = PagedLots.Find(id);
                string why;
                try
                {
                    why = all ? "edit town" : lot == null ? null : PagedLots.HouseholdRefusal(lot) ?? PagedLots.HurryReason(lot, far) ?? (lot.GetSimsCount() != 0 ? "a Sim is on the lot" : null);
                }
                catch (Exception e) { why = "check threw " + e.GetType().Name + " (unknown scope)"; }
                if (why == null) continue;
                Say(PageIn(id, why));
                return;                              // one page-in per second
            }
        }

        static string PageIn(ulong id, string why)
        {
            double tickBase = 0;
            for (int i = 0; i < 5; i++) tickBase += PagedLots.Tick();
            tickBase /= 5;
            ulong t0 = Native.Micros();
            int rc = Native.BornBegin(id, LoadSaveManager.GetCurrentGameGuid(), WorldName(), (int)(tickBase * 1000), 0), steps = 0;
            try
            {
                while (rc == 1)
                {
                    Simulator.Sleep(0);
                    bool saving = false;
                    try { saving = Sims3.Gameplay.UI.Responder.Instance.OptionsModel.SaveGameInProgress; } catch (Exception) { saving = true; }
                    if (saving) Native.LoadAHurry("a save is starting");
                    rc = Native.LoadAStep(); steps++;
                }
            }
            finally { if (rc == 1) { Native.LoadAAbort(); rc = -32; } }
            int now = Native.BornDone(id, rc);
            if (now > 0) Recompute(id);
            int count = now; uint census = now > 0 ? ClassCensus(id, out count) : 0;
            uint wantN = Native.BornExpect(id, 0), wantC = Native.BornExpect(id, 1), wantW = Native.BornExpect(id, 2);
            uint worth = 0; try { worth = (uint)World.GetLotWorth(id); } catch (Exception) { }
            string cmp = now <= 0 ? "none" : wantN == 0 ? "unknown" : count == wantN && census == wantC && worth == wantW ? "equal" : "differs";
            if (rc != 0 && now > 0) PagedLots.Damage("born page-in " + rc + ": the lot is partly built");
            return "atlas:born pagein lot=0x" + id.ToString("X16") + " why=" + why + " rc=" + rc + " path=" + (Native.LoadAPath() == 2 ? "A" : "EA") + " ticks=" + steps
                + " ms=" + ((Native.Micros() - t0) / 1000.0).ToString("F1") + " objects=" + count + " vanilla=" + wantN + " worth=" + worth + " vanilla-worth=" + wantW
                + " census=" + cmp + (cmp == "differs" ? " (" + census.ToString("X8") + " vs " + wantC.ToString("X8") + ")" : "");
        }

        // "born mark <n>", "born in <lot|all>", "born status"; the result line starts "p1: RESULT PASS|FAIL|REFUSED"
        public static string Command(string[] w)
        {
            string r;
            try { r = Run(w); }
            catch (MissingMethodException) { r = "REFUSED native probe absent"; }
            catch (Exception e) { r = "FAIL " + e.GetType().Name + ": " + e.Message; }
            return "p1: RESULT " + r;
        }

        static string Run(string[] w)
        {
            string op = w.Length > 1 ? w[1] : "status";
            if (op == "status") return (Count() < 0 ? "REFUSED born paged off" : "PASS born status lots " + Count());
            if (op == "mark")
            {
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
            if (op == "compare")
            {
                // T9: a lot that was never skipped, through the same recompute and census, against itself before
                // "auto": the first community lot with no household that is not an empty born lot
                Lot lot = null;
                if (w.Length < 3 || w[2] == "auto")
                {
                    Dictionary<ulong, bool> empty = new Dictionary<ulong, bool>();
                    for (int i = 0; i < Count(); i++) empty[Native.BornId(i)] = true;
                    foreach (Lot l in LotManager.AllLots)
                        if (l != null && !l.IsWorldLot && l.IsCommunityLot && l.Household == null && !empty.ContainsKey(l.LotId) && Native.LotCount(l.LotId) > 0) { lot = l; break; }
                }
                else lot = PagedLots.Find(ulong.Parse(w[2].StartsWith("0x") ? w[2].Substring(2) : w[2], System.Globalization.NumberStyles.HexNumber));
                if (lot == null) return "FAIL born compare: no such lot";
                int c0; uint h0 = ClassCensus(lot.LotId, out c0); int w0 = World.GetLotWorth(lot.LotId);
                Recompute(lot.LotId);
                int c1; uint h1 = ClassCensus(lot.LotId, out c1); int w1 = World.GetLotWorth(lot.LotId);
                string t = "born compare lot 0x" + lot.LotId.ToString("X16") + " objects " + c1 + " worth " + w1;
                return (c0 == c1 && h0 == h1 && w0 == w1 ? "PASS " : "FAIL ") + t + (w0 != w1 ? " (worth before " + w0 + ")" : "");
            }
            if (op == "in")
            {
                if (Count() <= 0) return Count() < 0 ? "REFUSED born paged off" : "REFUSED born in: no empty born lot";
                List<ulong> ids = new List<ulong>();
                if (w.Length > 2 && w[2] != "all") ids.Add(ulong.Parse(w[2].StartsWith("0x") ? w[2].Substring(2) : w[2], System.Globalization.NumberStyles.HexNumber));
                else for (int i = 0; i < Native.BornCount(); i++) ids.Add(Native.BornId(i));
                int equal = 0, differ = 0, failed = 0;
                foreach (ulong id in ids)
                {
                    string line = PageIn(id, "command");
                    Say(line);
                    if (line.Contains(" rc=0 ") && line.Contains("census=equal")) equal++;
                    else if (line.Contains(" rc=0 ")) differ++;
                    else failed++;
                }
                string tail = "born in lots " + ids.Count + " census equal " + equal + " differs " + differ + " failed " + failed;
                return (failed == 0 && differ == 0 ? "PASS " : "FAIL ") + tail;
            }
            return "FAIL unknown born command '" + op + "'";
        }
    }
}
