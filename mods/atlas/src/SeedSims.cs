// Game half of seed-only far Sims, phases P1-P4 (sims-3-modernization docs/361 §6.1; Atlas docs/048): with [Regions] SeedSims=1 in atlas.ini,
// at every world load it reads the world's seed from the sidecar (or draws a new one), runs G over every lot EA holds
// empty and logs the population hash; after every EA save it writes the sidecar (seed, pg, stamp, hash). It creates,
// changes and removes nothing in the game: P1 is the generator and its file only. P2-P4 (each its own switch, default 0,
// each needing SeedSims=1): SeedLooksBake=1 lets the harness bake the looks pool (SeedLooks), SeedShadow=1 lets the
// harness create a generated household on the farthest free slot (Shadow) and runs the hourly go-far pass (evict or
// promote, SeedHouse), SeedSave=1 adds the save gate (order 40: an evict still pending or a household Sim outside the
// world refuses a normal save) and the pre-save audit (transient households promoted, no relationship to a generated id
// outside the save). Born-paged far lots (docs/036) join the slot list as virtual only: never created, found by Virtual.
//
// Household rule: the active household's home and properties are never slots, and with the active household unknown no
// lot is (unknown = household). A lot with an EA household, or whose planned ids meet an EA Sim, is left to EA.
// No mod data in the .sims3: the only file is <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\<game guid>.seed.jsonl.
// Without the mod the save is a plain EA save (nothing of ours is in it); the next modded load reads the stamp: equal ->
// same seed and a hash compare; a stamp that moved (travel return, older save, save without the mod) -> stale, same seed,
// no compare (docs/361 §6.6). A save under a new game id is written under that id.
//
// Needs atlas.asi with seedsims.cpp (internal calls Atlas.SeedNative::*, registered only with SeedSims=1); without them
// the first call throws and the feature stays off. Booted from Atlas.Instantiator (SeedSims.Boot). The sidecar is written
// by the shared SaveBracket's Post handler (order 40), after EA's save body and only when it returned kNoError (0), for
// normal and travel saves: never from inside EA's object writer, and never ahead of a save that failed (docs/361 §6.6).
using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Text;
using Sims3.Gameplay;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Utilities;
using Sims3.SimIFace;

namespace Atlas
{
    // Registered by atlas.asi (seedsims.cpp) only with [Regions] SeedSims=1.
    public static class SeedNative
    {
        // "SeedSims", "Verbose", "Version" -> value read back; -1 unknown name
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Switch(string name);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Log(string line);
        // sidecar of key (16 hex digits): length read into the native buffer, -1 no file, -2 refused (key, size, read error)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int ReadLen(string key);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int ReadChar(int index);
        // writes text (ASCII) to the sidecar of key through a temp file and a rename: 0 ok, else an error code
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Write(string key, string text);
        // 64 bits from the OS random source (a new world seed; never EA's random streams)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern ulong NewSeed();
        // test use: deletes every <16 hex>.seed.jsonl in the sidecar folder; count, -1 folder missing
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Clean();
    }

    public static class SeedSims
    {
        public const string kVersion = "0.2.0-seed2";
        public const float kFarBand = 200f;  // m: docs/322 middle band; past it from every household Sim and the camera = far
        static int sShadow, sSave, sBake;   // P3, P4, P2 bake switches as read back (-1 = asi without them)
        static List<ulong> sSlots = new List<ulong>(), sBorn = new List<ulong>();
        static int cShadow, cFindMiss;
        static int sState;          // 0 not tried, 1 on, -1 off
        static int sVerbose;
        static string sBracket = "not tried";
        static string sKey, sWorld, sStatus;
        static SeedCore.World sCur;  // this world's seed and pg; null = stand down for this world
        static int sLots = -1, sMembers = -1;  // last generation of this world; -1 none
        static ulong sHash;
        static readonly Dictionary<string, ulong> sSeen = new Dictionary<string, ulong>();  // key|world -> seed at its first load this session
        static int cReseed, cKeyChanged;
        static int cLoads, cGens, cWrites, cWriteFail, cMissing, cStale, cBad, cVersion, cPgNew, cCollide, cEa, cHousehold, cMatch, cMismatch, cErrors, cLotLines;

        // hook-in point (Instantiator): event handlers only, no internal call yet (no race with the native registration)
        public static void Boot()
        {
            // in a try (ReadyCore.Guard, docs/052 §4.1): a throw here would skip every load-finished handler after it
            World.OnWorldLoadFinishedEventHandler += delegate { string e = ReadyCore.Guard("seed load", delegate { OnLoad(); }); if (e != null) Say("atlas:seed " + e); };
            World.OnWorldQuitEventHandler += delegate { string e = ReadyCore.Guard("seed quit", delegate { OnQuit(); }); if (e != null) Say("atlas:seed " + e); };
        }

        public static void Say(string line) { if (AtlasNative.Has(AtlasNative.kSeed)) { try { SeedNative.Log(line); } catch (Exception) { } } }

        static bool On()
        {
            if (sState != 0) return sState == 1;
            if (!AtlasNative.Decided("seed", AtlasNative.kSeed, OnLoad)) return false; // not known yet (docs/031 §16.2): OnLoad runs again
            sState = -1;
            int sw, native;
            if (!AtlasNative.Has(AtlasNative.kSeed)) return false; // never call a missing internal call (AtlasNative.cs)
            try
            {
                sw = SeedNative.Switch("SeedSims"); sVerbose = SeedNative.Switch("Verbose"); native = SeedNative.Switch("Version");
                sShadow = SeedNative.Switch("SeedShadow"); sSave = SeedNative.Switch("SeedSave"); sBake = SeedNative.Switch("SeedLooksBake");
            }
            catch (Exception) { return false; }  // asi without seedsims.cpp, or SeedSims=0: nothing registered
            if (sw != 1) return false;
            string bad = SeedCore.SelfCheck();
            if (bad != null) { Say("atlas:seed self-check FAIL " + bad + ": feature off"); return false; }
            SaveBracket.PreHandler pre = null;
            if (sSave == 1)
            {
                pre = delegate(string kind, bool travelling) { try { SeedHouse.PreSave(); } catch (Exception e) { cErrors++; Say("atlas:seed ERROR P4 pre-save: " + e.GetType().Name + " " + e.Message); } return null; };
                string g = SaveBracket.RegisterGate("seed", 40, delegate(string kind, LoadSaveFileInfo info, bool travelling) { return SeedHouse.Gate(kind != "save"); });
                if (g != null) { Say("atlas:seed SeedSave gate refused (" + g + "): feature off"); return false; }
            }
            sBracket = SaveBracket.Register("seed", 40, pre, delegate(object token, string kind, uint result) { SavePost(kind, result); }) ?? "ok";
            if (sShadow == 1) AlarmManager.Global.AddAlarmRepeating(1f, TimeUnit.Hours, FarPass, 1f, TimeUnit.Hours, "Atlas seed far pass", AlarmType.NeverPersisted, null);
            sState = 1;
            Say("atlas:seed on " + kVersion + " (SeedSims=1, Verbose=" + sVerbose + "), native " + native + ", pg newest " + SeedCore.kPgNewest
                + ", self-check PASS, save bracket " + sBracket + ", looksBake=" + sBake + " shadow=" + sShadow + " save=" + sSave);
            return true;
        }

        static string ReadFile(string key)
        {
            if (!AtlasNative.Has(AtlasNative.kSeed)) return null; // never call a missing internal call (icall-guard-check)
            int n = SeedNative.ReadLen(key);
            if (n == -1) return null;
            if (n < 0) return "";  // refused: Parse says bad
            StringBuilder b = new StringBuilder(n);
            for (int i = 0; i < n; i++) b.Append((char)SeedNative.ReadChar(i));
            return b.ToString();
        }

        static void OnLoad()
        {
            if (!AtlasNative.Has(AtlasNative.kSeed)) return; // never call a missing internal call (icall-guard-check)
            sCur = null; sKey = null; sWorld = null; sStatus = null; sLots = -1; sMembers = -1; sHash = 0;
            if (!On()) return;
            try
            {
                cLoads++;
                sKey = LoadSaveManager.GetCurrentGameGuid().ToString("x16");
                sWorld = SeedCore.Clean(GameUtils.GetCurrentWorld().ToString());
                long ticks = SimClock.CurrentTicks;
                int sims = DescriptionCount();
                SeedCore.World st;
                sStatus = SeedCore.Resolve(ReadFile(sKey), sWorld, ticks, sims, SeedNative.NewSeed(), out st);
                Count(sStatus);
                Say("atlas:seed load world=" + sWorld + " key=" + sKey + " status=" + sStatus + " pg=" + st.Pg + " seed=" + SeedCore.Hex16(st.Seed)
                    + " ticks=" + ticks + " sims=" + sims);
                if (sStatus == "pgnew") { Say("atlas:seed SKIP pgnew world=" + sWorld + ": generator " + st.Pg + " is newer than this build (" + SeedCore.kPgNewest + "); nothing generated, sidecar left as it is"); return; }
                sCur = st;
                ulong first;
                if (sSeen.TryGetValue(sKey + "|" + sWorld, out first))
                {
                    if (first != st.Seed) { cReseed++; Say("atlas:seed RESEED world=" + sWorld + " key=" + sKey + " status=" + sStatus + ": seed " + SeedCore.Hex16(first) + " -> " + SeedCore.Hex16(st.Seed)); }
                }
                else sSeen[sKey + "|" + sWorld] = st.Seed;
                Census c = Run(st.Seed, st.Pg, ticks);
                cGens++; sLots = c.Refused == null ? c.Lots.Count : -1; sMembers = c.Members; sHash = c.Hash;
                Say("atlas:seed gen world=" + sWorld + " pg=" + st.Pg + " t=" + ticks + " lots=" + c.Lots.Count + " members=" + c.Members
                    + " skip household=" + c.Household + " ea=" + c.Ea + " collide=" + c.Collide + " notResidential=" + c.NotResidential
                    + " hash=" + SeedCore.Hex16(c.Hash) + (c.Refused != null ? " refused=" + c.Refused : ""));
                sSlots = c.Refused == null ? c.Lots : new List<ulong>();
                sBorn = BornSlots();
                if (sShadow == 1 || sBake == 1) Say("atlas:seed looks pool pg=" + st.Pg + " " + SeedLooks.Open(st.Pg) + (sBorn.Count > 0 ? ", born-paged virtual slots=" + sBorn.Count : ""));
                if (sStatus == "ok" && st.Hash != 0 && c.Refused == null)
                {
                    if (st.Hash == c.Hash && st.Lots == c.Lots.Count) { cMatch++; Say("atlas:seed regen match world=" + sWorld + " lots=" + c.Lots.Count + " hash=" + SeedCore.Hex16(c.Hash)); }
                    else { cMismatch++; Say("atlas:seed regen MISMATCH world=" + sWorld + " file lots=" + st.Lots + " hash=" + SeedCore.Hex16(st.Hash) + ", now lots=" + c.Lots.Count + " hash=" + SeedCore.Hex16(c.Hash)); }
                }
            }
            catch (Exception e) { cErrors++; sCur = null; Say("atlas:seed ERROR S1 load: " + e.GetType().Name + " " + e.Message); }
        }

        // for the harness (reflect_call Atlas.SeedSims.State): the last load of this session
        public static Dictionary<string, object> State()
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            r["on"] = sState == 1; r["status"] = sStatus ?? ""; r["world"] = sWorld ?? ""; r["lots"] = sLots; r["members"] = sMembers;
            r["hash"] = SeedCore.Hex16(sHash); r["loads"] = cLoads; r["match"] = cMatch; r["mismatch"] = cMismatch; r["writes"] = cWrites;
            r["writeFail"] = cWriteFail; r["collide"] = cCollide; r["errors"] = cErrors;
            r["seed"] = sCur != null ? SeedCore.Hex16(sCur.Seed) : ""; r["reseed"] = cReseed; r["keyChanged"] = cKeyChanged; r["stale"] = cStale;
            r["shadowSwitch"] = sShadow; r["saveSwitch"] = sSave; r["bakeSwitch"] = sBake; r["looks"] = SeedLooks.Status(); r["looksOk"] = SeedLooks.Ready; r["looksMiss"] = SeedLooks.OutfitMisses;
            r["shadow"] = cShadow; r["slots"] = sSlots.Count; r["born"] = sBorn.Count; r["findMiss"] = cFindMiss;
            SeedHouse.Fill(r);
            return r;
        }

        // for the harness only (first step of the gen job): delete every seed sidecar, forget this session's seeds and
        // resolve the loaded world again, so it starts from status missing. Returns State().
        public static Dictionary<string, object> CleanAndReload()
        {
            if (!AtlasNative.Has(AtlasNative.kSeed)) return State(); // never call a missing internal call (icall-guard-check)
            if (!On()) return State();
            int n = SeedNative.Clean();
            Say("atlas:seed clean-reload: " + n + " sidecar(s) deleted, resolving the loaded world again");
            sSeen.Clear();
            OnLoad();
            return State();
        }

        static void Count(string status)
        {
            if (status == "missing") cMissing++; else if (status == "stale") cStale++; else if (status == "bad") cBad++;
            else if (status == "version") cVersion++; else if (status == "pgnew") cPgNew++;
        }

        static void OnQuit()
        {
            if (sState != 1) return;
            Say("atlas:seed counters loads=" + cLoads + " gens=" + cGens + " writes=" + cWrites + " writeFail=" + cWriteFail + " missing=" + cMissing
                + " stale=" + cStale + " bad=" + cBad + " version=" + cVersion + " pgnew=" + cPgNew + " household=" + cHousehold + " ea=" + cEa
                + " collide=" + cCollide + " reseed=" + cReseed + " keyChanged=" + cKeyChanged + " match=" + cMatch + " mismatch=" + cMismatch + " errors=" + cErrors
                + " shadow=" + cShadow + " findMiss=" + cFindMiss + " " + SeedHouse.Counters() + " " + SeedLooks.Counters());
            sCur = null;
            SeedHouse.Quit(); SeedLooks.Quit(); sSlots = new List<ulong>(); sBorn = new List<ulong>();
        }

        // switch read back for SeedLooks (1 = on); an asi without the name answers -1 = off
        public static bool Switch(string name)
        {
            if (sState != 1) return false;
            if (name == "SeedLooksBake") return sBake == 1;
            if (name == "SeedShadow") return sShadow == 1;
            if (name == "SeedSave") return sSave == 1;
            return false;
        }

        static void FarPass()
        {
            if (sState != 1 || sShadow != 1 || !GameStates.IsLiveState || GameStates.IsGameShuttingDown) return;  // never in CAS, build or menus
            try { SeedHouse.Pass(kFarBand); } catch (Exception e) { cErrors++; Say("atlas:seed ERROR P3 pass: " + e.GetType().Name + " " + e.Message); }
        }

        // P4 join: lots born paged (docs/036, skipped at birth) are slots that are never created, only answered by Virtual
        static List<ulong> BornSlots()
        {
            List<ulong> r = new List<ulong>();
            if (!AtlasNative.Has(AtlasNative.kBorn)) return r;
            try { int n = Native.BornCount(); for (int i = 0; i < n; i++) r.Add(Native.BornId(i)); } catch (Exception) { r.Clear(); }
            return r;
        }

        // harness (P3 shadow, docs/361 §6.1): one generated household on the free slot farthest from the household's home
        // (at least 2 x kFarBand), created from G at this tick; live = 1 instantiates the members on the lot. Returns State().
        public static Dictionary<string, object> Shadow(int live)
        {
            if (!On() || sShadow != 1 || sCur == null) { Say("atlas:seed shadow refused: " + (sShadow != 1 ? "SeedShadow=0" : "no world state")); return State(); }
            Household act = Household.ActiveHousehold;
            if (act == null || act.LotHome == null) { Say("atlas:seed shadow refused: active household unknown"); return State(); }
            Vector3 home = act.LotHome.Position;
            List<ulong> lots = new List<ulong>(); List<float> dist = new List<float>();
            foreach (ulong id in sSlots)
            {
                Lot l = LotManager.GetLot(id);
                if (l == null || l.Household != null) continue;
                float dx = l.Position.x - home.x, dz = l.Position.z - home.z;
                lots.Add(id); dist.Add((float)Math.Sqrt(dx * dx + dz * dz));
            }
            int pick = SeedRules.ShadowPick(lots, dist, 2 * kFarBand);
            if (pick < 0) { Say("atlas:seed shadow refused: no free slot " + (2 * kFarBand) + " m from the household's home (slots " + lots.Count + ")"); return State(); }
            SeedCore.Household spec = SeedCore.Generate(sCur.Seed, lots[pick], SimClock.CurrentTicks, sCur.Pg);
            Household h;
            ulong begin = SafeMicros();
            string why = SeedHouse.Create(spec, sCur.Seed, LotManager.GetLot(lots[pick]), live == 1, out h);
            ulong us = begin != 0 ? SafeMicros() - begin : 0;
            if (why == null) cShadow++;
            Say("atlas:seed shadow lot=" + lots[pick] + " dist=" + (int)dist[pick] + " members=" + spec.Members.Count + " live=" + live
                + (why == null ? " created household=" + h.HouseholdId + " us=" + us : " FAIL " + why));
            return State();
        }

        static ulong SafeMicros() { if (!AtlasNative.Has(AtlasNative.kP1)) return 0; try { return Native.Micros(); } catch (Exception) { return 0; } }

        // harness (C5): evicted objects still alive after a full collection (seedEvictLeft, must be 0)
        public static int Leak() { int n = SeedHouse.LeakCheck(); Say("atlas:seed leak check evictLeft=" + n + " pending=" + SeedHouse.Pending()); return n; }

        // P4 virtual record: the generated member an id names in this world now ("" = none). The SimDescription.Find miss
        // hook of docs/359 calls this once that build is in; seedFindMiss counts hits (must stay 0, docs/361 §3).
        public static string Virtual(ulong id)
        {
            if (sState != 1 || sCur == null) return "";
            List<ulong> all = new List<ulong>(sSlots); all.AddRange(sBorn);
            ulong lot;
            SeedCore.Member m = SeedRules.FindVirtual(sCur.Seed, all, SimClock.CurrentTicks, sCur.Pg, id, out lot);
            if (m == null) return "";
            cFindMiss++;
            Say("atlas:seed virtual id=" + SeedCore.Hex16(id) + " lot=" + lot + " slot=" + m.Slot);
            return "lot=" + lot + " slot=" + m.Slot + " born=" + (sBorn.Contains(lot) ? 1 : 0);
        }

        static int DescriptionCount()
        {
            int n = 0;
            if (Household.sHouseholdList != null) foreach (Household h in Household.sHouseholdList) n += h.AllSimDescriptions.Count;
            return n;
        }

        sealed class Census
        {
            public List<ulong> Lots = new List<ulong>();
            public int Members, Household, Ea, Collide, NotResidential;
            public ulong Hash;
            public string Refused;
        }

        // every EA id the collision test must see: descriptions in households and the mini records of other worlds
        static Dictionary<ulong, bool> EaIds()
        {
            Dictionary<ulong, bool> ids = new Dictionary<ulong, bool>();
            if (Household.sHouseholdList != null) foreach (Household h in Household.sHouseholdList) foreach (SimDescription d in h.AllSimDescriptions) if (d != null) ids[d.SimDescriptionId] = true;
            // EA keeps the mini records in a private static map (MiniSimDescription.sMiniSims [verified, Steam 1.67 decompile])
            FieldInfo f = typeof(MiniSimDescription).GetField("sMiniSims", BindingFlags.Static | BindingFlags.NonPublic);
            Dictionary<ulong, MiniSimDescription> mini = f != null ? f.GetValue(null) as Dictionary<ulong, MiniSimDescription> : null;
            if (f == null) throw new MissingFieldException("MiniSimDescription", "sMiniSims");  // cannot see every EA id: refuse
            if (mini != null) foreach (ulong id in mini.Keys) ids[id] = true;
            return ids;
        }

        static Census Run(ulong seed, int pg, long t)
        {
            Census c = new Census();
            Household hh = Household.ActiveHousehold;
            if (hh == null) { c.Refused = "active household unknown"; c.Hash = SeedCore.kFnvBasis; return c; }
            Dictionary<ulong, bool> mine = new Dictionary<ulong, bool>();
            if (hh.LotHome != null) mine[hh.LotHome.LotId] = true;
            foreach (Sims3.UI.IPropertyData p in hh.RealEstateManager.AllProperties) mine[p.LotId] = true;
            Dictionary<ulong, bool> ea = EaIds();
            foreach (Lot lot in LotManager.AllLots)
            {
                if (lot == null || lot.IsWorldLot) continue;
                bool collide = false;
                bool residential = lot.IsResidentialLot, household = mine.ContainsKey(lot.LotId) || lot.Household == hh, eaHh = lot.Household != null;
                if (!household && residential && !eaHh) foreach (ulong id in SeedCore.PlannedIds(seed, lot.LotId, t, pg)) if (ea.ContainsKey(id)) collide = true;
                switch (SeedCore.SlotAction(residential, household, eaHh, collide))
                {
                    case SeedCore.kGen: c.Lots.Add(lot.LotId); break;
                    case SeedCore.kSkipHousehold: c.Household++; break;
                    case SeedCore.kSkipEa: c.Ea++; break;
                    case SeedCore.kSkipCollide: c.Collide++; Say("atlas:seed collide lot=" + lot.LotId + ": an EA Sim carries a planned id; lot left to EA"); break;
                    default: c.NotResidential++; break;
                }
            }
            cHousehold += c.Household; cEa += c.Ea; cCollide += c.Collide;
            c.Hash = SeedCore.PopulationHash(seed, c.Lots, t, pg, out c.Members);
            if (sVerbose == 1)
                foreach (ulong lot in c.Lots) if (cLotLines++ < 40) Say("atlas:seed lot " + SeedCore.Generate(seed, lot, t, pg).ToLine());
            return c;
        }

        // after EA's save body (the game is paused through the save, so the clock and the description count are the ones EA
        // just wrote): the stamp, the seed and the hash of G at this tick. A failed save writes nothing.
        static void SavePost(string kind, uint result)
        {
            if (sState != 1 || sCur == null || sKey == null) return;
            if (result != 0) { Say("atlas:seed write skipped " + kind + ": save result " + result); return; }
            long ticks = SimClock.CurrentTicks;
            try
            {
                Census c = Run(sCur.Seed, sCur.Pg, ticks);
                SeedCore.World w = new SeedCore.World();
                w.Name = sWorld; w.Ticks = ticks; w.Sims = DescriptionCount(); w.Seed = sCur.Seed; w.Pg = sCur.Pg;
                w.Hash = c.Refused == null ? c.Hash : 0; w.Lots = c.Refused == null ? c.Lots.Count : 0;
                // a save under a new name may carry a new game id: write under the id EA has now, from this play's file,
                // so the new save keeps its seed and the original save's file keeps its stamp
                string now = LoadSaveManager.GetCurrentGameGuid().ToString("x16"), from = sKey;
                if (now != sKey)
                {
                    cKeyChanged++;
                    Say("atlas:seed key changed " + kind + ": load key=" + sKey + " save key=" + now + "; writing under the save key, the load key's file is left as it is");
                    sKey = now;
                }
                string text = SeedCore.Format(kVersion, sKey, SeedCore.Merge(ReadFile(from), w));
                int rc = SeedNative.Write(sKey, text);
                if (rc == 0) cWrites++; else cWriteFail++;
                Say("atlas:seed write " + kind + " world=" + sWorld + " ticks=" + ticks + " sims=" + w.Sims + " lots=" + w.Lots + " hash=" + SeedCore.Hex16(w.Hash) + " rc=" + rc);
            }
            catch (Exception e) { cErrors++; Say("atlas:seed ERROR S2 write: " + e.GetType().Name + " " + e.Message); }
        }
    }
}
