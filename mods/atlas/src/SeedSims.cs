// Game half of seed-only far Sims, phase P1 (sims-3-modernization docs/361 §6.1): with [Regions] SeedSims=1 in atlas.ini,
// at every world load it reads the world's seed from the sidecar (or draws a new one), runs G over every lot EA holds
// empty and logs the population hash; after every EA save it writes the sidecar (seed, pg, stamp, hash). It creates,
// changes and removes nothing in the game: P1 is the generator and its file only. Household objects come in P3.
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
        public const string kVersion = "0.1.0-seed1";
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
            World.OnWorldLoadFinishedEventHandler += delegate { OnLoad(); };
            World.OnWorldQuitEventHandler += delegate { OnQuit(); };
        }

        static void Say(string line) { if (AtlasNative.Has(AtlasNative.kSeed)) { try { SeedNative.Log(line); } catch (Exception) { } } }

        static bool On()
        {
            if (sState != 0) return sState == 1;
            if (!AtlasNative.Decided("seed", AtlasNative.kSeed, OnLoad)) return false; // not known yet (docs/031 §16.2): OnLoad runs again
            sState = -1;
            int sw, native;
            if (!AtlasNative.Has(AtlasNative.kSeed)) return false; // never call a missing internal call (AtlasNative.cs)
            try { sw = SeedNative.Switch("SeedSims"); sVerbose = SeedNative.Switch("Verbose"); native = SeedNative.Switch("Version"); }
            catch (Exception) { return false; }  // asi without seedsims.cpp, or SeedSims=0: nothing registered
            if (sw != 1) return false;
            string bad = SeedCore.SelfCheck();
            if (bad != null) { Say("atlas:seed self-check FAIL " + bad + ": feature off"); return false; }
            sBracket = SaveBracket.Register("seed", 40, null, delegate(object token, string kind, uint result) { SavePost(kind, result); }) ?? "ok";
            sState = 1;
            Say("atlas:seed on " + kVersion + " (SeedSims=1, Verbose=" + sVerbose + "), native " + native + ", pg newest " + SeedCore.kPgNewest
                + ", self-check PASS, save bracket " + sBracket);
            return true;
        }

        static string ReadFile(string key)
        {
            int n = SeedNative.ReadLen(key);
            if (n == -1) return null;
            if (n < 0) return "";  // refused: Parse says bad
            StringBuilder b = new StringBuilder(n);
            for (int i = 0; i < n; i++) b.Append((char)SeedNative.ReadChar(i));
            return b.ToString();
        }

        static void OnLoad()
        {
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
            return r;
        }

        // for the harness only (first step of the gen job): delete every seed sidecar, forget this session's seeds and
        // resolve the loaded world again, so it starts from status missing. Returns State().
        public static Dictionary<string, object> CleanAndReload()
        {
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
                + " collide=" + cCollide + " reseed=" + cReseed + " keyChanged=" + cKeyChanged + " match=" + cMatch + " mismatch=" + cMismatch + " errors=" + cErrors);
            sCur = null;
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
