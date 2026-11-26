// Class (b) pick sites of the far description store, demographic group (docs/045 §8.2). See FarDescSites.cs for the
// rules; the pure parts are in FarDescRulesDemo.cs. Rodney's choice (2026-11-27): precomputed shares.
//   Demographics.Collect    at evict, EA's own Add calls run on a copy of every live demographic for the group's
//                           households and Sims (Collect's own rules: no special household, no non-playable ghost, pets
//                           only where the demographic takes them); the change is the group's share (FarDescDemo),
//                           kept in the record's facet section (share rows) and in the index. Collect runs EA's body, then
//                           adds the sum of the stored shares and runs EA's Complete and error sum again (both are pure
//                           functions of the counters). Copies are not cleared first: the copy of the household
//                           too-big / too-small demographics shares its lot dictionary with the live one, so a Clear on
//                           the copy would clear the live one [verified, decompile]; the share is after minus before.
//                           Near-exact (accepted): float sums in another order, the friend histograms' RemoveItem clamp
//                           sees another bucket state; counted mhDemoShared. Collection fields (lot dictionaries, the
//                           roommate list) only change for households with a home lot, which a stored one never has
//                           [inferred per demographic]; a change there is counted (mhDemoUnshared) and logged.
//   seven ratio getters     EA's counter (filled by Collect, shares included) over EveryHumanSimDescription plus the
//                           stored humans; elder density counts resident and stored elders. From the facet rows: exact.
//   PromSituation           the push one-shot yields, so the swap is on the non-yielding method that starts it: stored
//                           teens load back first and EA's own one-shot then walks them (order: loaded groups last).
//   Secrets                 the five age-bucket draws over residents plus stored Sims (facet rows), EA's draw rule;
//                           only drawn Sims load back. Exact odds.
// Shares drop when a group loads back (IndexRemove) and at quit (IndexReset). The stored Sims' ages are those at evict;
// aging while stored applies at load-back (MH-7), so a Sim that would have aged meanwhile counts at its old age.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using Sims3.Gameplay;
using Sims3.Gameplay.Abstracts;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Situations;
using Sims3.Gameplay.Socializing;
using Sims3.Gameplay.StoryProgression;
using Sims3.SimIFace.CAS;

namespace Atlas
{
    static class FarDescSitesDemo
    {
        const BindingFlags kInst = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;
        const BindingFlags kStat = BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;
        internal static readonly string[] kOccult = { "Vampire", "Mermaid", "ServoBot", "Werewolf", "Fairy", "Witch" };

        internal static void Apply()
        {
            Type dm = typeof(Demographics), hk = typeof(FdDemoHook);
            FarDesc.Site("Demographics.Collect", dm, "Collect", Type.EmptyTypes, hk, "CollectHook", "CollectOrig");
            FarDesc.Site("Demographics.ElderDensityDemographic.Value", dm.GetNestedType("ElderDensityDemographic", kStat), "get_Value", Type.EmptyTypes, hk, "ElderHook", "ElderOrig");
            foreach (string o in kOccult)
                FarDesc.Site("Demographics." + o + "PopulationDemographic.Value", dm.GetNestedType(o + "PopulationDemographic", kStat), "get_Value", Type.EmptyTypes, hk, o + "Hook", o + "Orig");
            FarDesc.Site("PromSituation.PushAllNpcTeensToLocationOneShot", typeof(PromSituation), "PushAllNpcTeensToLocation", Type.EmptyTypes, hk, "PromHook", "PromOrig");
            FarDesc.Site("Secrets.GetFormatedString", typeof(Secrets), "GetFormatedString", new Type[] { typeof(Sim), typeof(Sim), typeof(string) }, typeof(FdSecretsHook), "SecretsHook", "SecretsOrig");
        }

        // ---- shares (index: group id -> share; dropped at load-back and quit) ----

        static readonly Dictionary<ulong, Dictionary<uint, double>> sShares = new Dictionary<ulong, Dictionary<uint, double>>();
        static Dictionary<uint, double> sTotal;  // sum over sShares, null when it changed

        internal static void ShareSet(ulong gid, Dictionary<uint, double> share) { if (share != null) { sShares[gid] = share; sTotal = null; } }
        internal static void ShareDrop(ulong gid) { if (sShares.Remove(gid)) sTotal = null; }
        internal static void ShareReset() { sShares.Clear(); sTotal = null; sCountsAt = -1; }
        internal static int ShareCount { get { return sShares.Count; } }

        // one numeric field (or element of a float[] field) of a demographic's class chain below Demographic
        sealed class Slot { public FieldInfo F; public bool Array; public uint Key; public List<uint> Keys; }
        static readonly Dictionary<Type, List<Slot>> sSlots = new Dictionary<Type, List<Slot>>();
        static readonly Dictionary<Type, List<FieldInfo>> sColls = new Dictionary<Type, List<FieldInfo>>();

        static List<Slot> Slots(Type concrete)
        {
            List<Slot> s;
            if (sSlots.TryGetValue(concrete, out s)) return s;
            s = new List<Slot>(); List<FieldInfo> colls = new List<FieldInfo>();
            for (Type t = concrete; t != null && t != typeof(Demographics.Demographic) && t != typeof(object); t = t.BaseType)
                foreach (FieldInfo f in t.GetFields(kInst | BindingFlags.DeclaredOnly))
                {
                    if (FarDescDemo.Numeric(f.FieldType)) s.Add(new Slot { F = f, Key = FarDescDemo.KeyOf(concrete.Name, t.Name, f.Name, -1) });
                    else if (f.FieldType == typeof(float[])) s.Add(new Slot { F = f, Array = true, Keys = new List<uint>() });
                    else if (typeof(ICollection).IsAssignableFrom(f.FieldType)) colls.Add(f);
                }
            sSlots[concrete] = s; sColls[concrete] = colls;
            return s;
        }

        static uint ElemKey(Type concrete, Slot sl, int i)
        {
            while (sl.Keys.Count <= i) sl.Keys.Add(FarDescDemo.KeyOf(concrete.Name, sl.F.DeclaringType.Name, sl.F.Name, sl.Keys.Count));
            return sl.Keys[i];
        }

        static Dictionary<uint, double> Snap(Demographics.Demographic d)
        {
            Dictionary<uint, double> v = new Dictionary<uint, double>();
            Type c = d.GetType();
            foreach (Slot sl in Slots(c))
            {
                object x = sl.F.GetValue(d);
                if (!sl.Array) { v[sl.Key] = FarDescDemo.AsDouble(x); continue; }
                float[] a = x as float[];
                if (a != null) for (int i = 0; i < a.Length; i++) v[ElemKey(c, sl, i)] = a[i];
            }
            return v;
        }

        static int CollCounts(Demographics.Demographic d, List<int> into)
        {
            into.Clear();
            Slots(d.GetType());
            foreach (FieldInfo f in sColls[d.GetType()]) { ICollection c = f.GetValue(d) as ICollection; into.Add(c != null ? c.Count : -1); }
            return into.Count;
        }

        static FieldInfo fService, fDemographics;
        internal static Demographics Live()
        {
            if (fService == null) { fService = typeof(StoryProgressionService).GetField("sService", kStat); fDemographics = typeof(StoryProgressionService).GetField("mDemographics", kInst); }
            object svc = fService != null ? fService.GetValue(null) : null;
            return svc != null && fDemographics != null ? fDemographics.GetValue(svc) as Demographics : null;
        }

        // The group's share: EA's Add calls (Collect's rules) on a copy of each live demographic. null when story
        // progression has no demographics now (the group then stays: its share could not be added later).
        internal static Dictionary<uint, double> ComputeShare(List<Household> group)
        {
            Demographics live = Live();
            if (live == null) return null;
            Dictionary<uint, double> share = new Dictionary<uint, double>();
            List<int> before = new List<int>(), after = new List<int>();
            foreach (Demographics.Demographic src in live.DemographicList)
            {
                Demographics.Demographic d = src.Clone();
                Dictionary<uint, double> a = Snap(d);
                CollCounts(d, before);
                Demographics.Demographic.Interest i = d.InterestSet;
                foreach (Household h in group)
                {
                    if (h == null || h.IsSpecialHousehold) continue;
                    if ((i & Demographics.Demographic.Interest.Household) != 0) d.Add(h);
                    if ((i & Demographics.Demographic.Interest.SimDescription) == 0) continue;
                    foreach (SimDescription s in h.AllSimDescriptions)
                        if ((!s.IsGhost || s.IsPlayableGhost) && (s.IsHuman || !d.IgnorePets)) d.Add(s);
                }
                CollCounts(d, after);
                for (int k = 0; k < before.Count; k++)
                    if (before[k] != after[k]) { FarDesc.Count("mhDemoUnshared"); FarDesc.Say("atlas:fd demo-unshared " + d.GetType().Name + ": a collection field changed for a stored group (left out of the share)"); }
                foreach (KeyValuePair<uint, double> kv in FarDescDemo.Delta(a, Snap(d))) share[kv.Key] = kv.Value;
            }
            return share;
        }

        // After EA's Collect: every stored share added, then EA's Complete and the error sum again
        internal static void AddShares(Demographics ds)
        {
            if (sShares.Count == 0) return;
            if (sTotal == null) sTotal = FarDescDemo.Sum(sShares.Values);
            foreach (Demographics.Demographic d in ds.DemographicList)
            {
                Type c = d.GetType();
                foreach (Slot sl in Slots(c))
                {
                    double v;
                    if (!sl.Array)
                    {
                        if (sTotal.TryGetValue(sl.Key, out v)) { object n = FarDescDemo.Apply(sl.F.GetValue(d), v); if (n != null) sl.F.SetValue(d, n); }
                        continue;
                    }
                    float[] a = sl.F.GetValue(d) as float[];
                    if (a != null) for (int i = 0; i < a.Length; i++) if (sTotal.TryGetValue(ElemKey(c, sl, i), out v)) a[i] += (float)v;
                }
            }
            ds.TotalError = 0f;
            foreach (Demographics.Demographic d in ds.DemographicList) { d.CustomCollect(); d.Complete(); ds.TotalError += d.Error; }
            FarDesc.Count("mhDemoShared");
        }

        // ---- stored humans and elders from the facet rows (cached per index change) ----

        static int sCountsAt = -1;
        static FarDescDemo.Counts sCounts;
        internal static FarDescDemo.Counts Stored()
        {
            if (sCountsAt == FarDesc.IndexVersion) return sCounts;
            List<uint> ags = new List<uint>();
            FarDescCore.Facets f;
            foreach (ulong id in FarDesc.FarSimIds()) if (FarDesc.FacetOf(id, out f)) ags.Add(f.AgeGenderSpecies);
            sCounts = FarDescDemo.Count(ags); sCountsAt = FarDesc.IndexVersion;
            return sCounts;
        }

        internal static float Elder()
        {
            List<SimDescription> res = Household.EveryHumanSimDescription();
            int elders = 0;
            foreach (SimDescription d in res) if (d.Age == CASAgeGenderFlags.Elder) elders++;
            FarDescDemo.Counts s = Stored();
            FarDesc.Count("mhDemoShared");
            return FarDescDemo.ElderDensity(elders, s.Elders, res.Count, s.Humans);
        }

        static readonly Dictionary<Type, FieldInfo> sCounter = new Dictionary<Type, FieldInfo>();
        // EA's occult counter of this demographic (its only uint field: m<Occult>sInWorld) over residents plus stored humans
        internal static float Occult(object self)
        {
            FieldInfo f;
            Type t = self.GetType();
            if (!sCounter.TryGetValue(t, out f))
            {
                foreach (FieldInfo x in t.GetFields(kInst | BindingFlags.DeclaredOnly)) if (x.FieldType == typeof(uint) && x.Name.EndsWith("InWorld")) f = x;
                sCounter[t] = f;
            }
            uint n = f != null ? (uint)f.GetValue(self) : 0u;
            FarDesc.Count("mhDemoShared");
            return FarDescDemo.Ratio(n, Household.EveryHumanSimDescription().Count, Stored().Humans);
        }

        // ---- Prom: stored teens load back before EA's push one-shot starts ----

        static FieldInfo fPushOneShot;
        internal static void LoadTeens(object prom)
        {
            if (fPushOneShot == null) fPushOneShot = typeof(PromSituation).GetField("mPushNpcsOneShot", kInst);
            if (fPushOneShot == null || fPushOneShot.GetValue(prom) != null) return;  // EA starts no second one-shot
            List<ulong> teens = new List<ulong>();
            FarDescCore.Facets f;
            foreach (ulong id in FarDesc.FarSimIds())
                if (FarDesc.FacetOf(id, out f) && FarDescDemo.IsHuman(f.AgeGenderSpecies) && (f.AgeGenderSpecies & FarDescDemo.kTeen) != 0) teens.Add(id);
            int loaded = 0;
            foreach (ulong id in teens) if (FarDesc.LoadFar(id) != null) loaded++;  // boarding-school teens too: EA skips them
            FarDesc.Count("mhDemoPromLoads", loaded);
            if (teens.Count > 0) FarDesc.Say("atlas:fd prom: " + loaded + " of " + teens.Count + " stored teen(s) loaded back");
        }

        // ---- Secrets: five age-bucket draws over residents and stored Sims ----

        static MethodInfo mLocalize;
        internal static string Secrets(Sim sim1, Sim sim2, string key)
        {
            List<RabbitHole> holes = new List<RabbitHole>(Queries.GetObjects<RabbitHole>());
            if (holes.Count == 0) return null;
            RabbitHole hole = RandomUtil.GetRandomObjectFromList(holes);
            SimDescription a = sim1.SimDescription, b = sim2.SimDescription;
            List<ulong>[] bucket = { new List<ulong>(), new List<ulong>(), new List<ulong>() };
            List<ulong> all = new List<ulong>();
            Dictionary<ulong, SimDescription> res = new Dictionary<ulong, SimDescription>();
            foreach (SimDescription d in Household.EveryHumanSimDescription())
            {
                if (d == a || d == b) continue;
                int k = FarDescDemo.SecretsBucket((uint)d.Age);
                if (k < 0) continue;
                bucket[k].Add(d.SimDescriptionId); all.Add(d.SimDescriptionId); res[d.SimDescriptionId] = d;
            }
            FarDescCore.Facets f;
            foreach (ulong id in FarDesc.FarSimIds())
            {
                if (!FarDesc.FacetOf(id, out f) || !FarDescDemo.IsHuman(f.AgeGenderSpecies)) continue;
                int k = FarDescDemo.SecretsBucket(f.AgeGenderSpecies);
                if (k >= 0) { bucket[k].Add(id); all.Add(id); }
            }
            ulong[] picks = new ulong[5];
            if (!FarDescDemo.SecretsPick(bucket[0], bucket[1], bucket[2], all, delegate(int lo, int hi) { return RandomUtil.GetInt(lo, hi); }, picks)) return null;
            SimDescription[] p = new SimDescription[5];
            for (int i = 0; i < 5; i++)
            {
                if (!res.TryGetValue(picks[i], out p[i])) { p[i] = FarDesc.LoadFar(picks[i]); FarDesc.Count("mhPickFar"); }
                if (p[i] == null) return null;  // could not load back now (counted mhPickFallback): no secret text this time
            }
            if (mLocalize == null) mLocalize = typeof(Secrets).GetMethod("LocalizeString", kStat, null, new Type[] { typeof(bool[]), typeof(string), typeof(object[]) }, null);
            if (mLocalize == null) return null;
            bool[] fem = { p[0].IsFemale, p[1].IsFemale, p[2].IsFemale, p[3].IsFemale, p[4].IsFemale, false, a.IsFemale, b.IsFemale };
            FarDesc.Count("mhDemoShared");
            return mLocalize.Invoke(null, new object[] { fem, key, new object[] { p[0], p[1], p[2], p[3], p[4], hole.CatalogName } }) as string;
        }
    }

    // Swapped bodies; `this` is the game object (Demographics, a demographic, the prom situation). None yields.
    public class FdDemoHook
    {
        public void CollectHook()
        {
            if (!FarDesc.FarActive) { CollectOrig(); return; }
            CollectOrig();
            try { FarDescSitesDemo.AddShares((object)this as Demographics); }
            catch (Exception e) { FarDesc.Count("mhErrors"); FarDesc.Say("atlas:fd ERROR step demo-collect: " + e.GetType().Name + ": " + e.Message); }
        }
        public void CollectOrig() { }

        public float ElderHook() { if (!FarDesc.FarActive) return ElderOrig(); return FarDescSitesDemo.Elder(); }
        public float ElderOrig() { return 0f; }
        public float VampireHook() { if (!FarDesc.FarActive) return VampireOrig(); return FarDescSitesDemo.Occult(this); }
        public float VampireOrig() { return 0f; }
        public float MermaidHook() { if (!FarDesc.FarActive) return MermaidOrig(); return FarDescSitesDemo.Occult(this); }
        public float MermaidOrig() { return 0f; }
        public float ServoBotHook() { if (!FarDesc.FarActive) return ServoBotOrig(); return FarDescSitesDemo.Occult(this); }
        public float ServoBotOrig() { return 0f; }
        public float WerewolfHook() { if (!FarDesc.FarActive) return WerewolfOrig(); return FarDescSitesDemo.Occult(this); }
        public float WerewolfOrig() { return 0f; }
        public float FairyHook() { if (!FarDesc.FarActive) return FairyOrig(); return FarDescSitesDemo.Occult(this); }
        public float FairyOrig() { return 0f; }
        public float WitchHook() { if (!FarDesc.FarActive) return WitchOrig(); return FarDescSitesDemo.Occult(this); }
        public float WitchOrig() { return 0f; }

        public void PromHook()
        {
            if (!FarDesc.FarActive) { PromOrig(); return; }
            FarDescSitesDemo.LoadTeens(this);
            PromOrig();
        }
        public void PromOrig() { }
    }

    public static class FdSecretsHook
    {
        public static string SecretsHook(Sim sim1, Sim sim2, string key) { if (!FarDesc.FarActive) return SecretsOrig(sim1, sim2, key); return FarDescSitesDemo.Secrets(sim1, sim2, key); }
        public static string SecretsOrig(Sim sim1, Sim sim2, string key) { return null; }  // stub: receives EA's body
    }
}
