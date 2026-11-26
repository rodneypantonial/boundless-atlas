// Looks pool of seed-only far Sims, phase P2 (sims-3-modernization docs/361 §3.1; Atlas docs/048 §2): G picks a
// generated Sim's looks by index from outfits baked once with EA's own generator, so no CAS and no EA random draw runs
// when a generated household is created.
//
// Bake (authoring only, [Regions] SeedLooksBake=1, harness call Atlas.SeedLooks.Bake): per life stage and gender it makes
// perSlot Sims with Genetics.MakeSim (EA's random generator: allowed here, the bake runs once per pool and never in
// play), puts them in one new homeless household (never the active one, no lot) so the next EA save writes their
// outfits, and logs one line per outfit key. tools/looks-pool.ts then copies those outfits out of the scratch save into
// a pool package with our keys (SeedRules.PoolInstance) and the index. Nothing of the bake is in a player's save: the
// bake runs on a scratch save that is deleted after the copy.
//
// Reader (always, with SeedSims=1): the index resource of pg (type 0x0333406C, SeedRules.IndexInstance) from the
// installed pool package, read with LoadXMLString. No pool -> no create (P3 stays off for the world); a generated Sim is
// never built from EA's random CAS instead.
using System;
using System.Collections.Generic;
using Sims3.Gameplay.CAS;
using Sims3.SimIFace;
using Sims3.SimIFace.CAS;

namespace Atlas
{
    public static class SeedLooks
    {
        static SeedRules.Pool sPool;
        static string sWhy = "not read";
        static int sPg = -1;
        static Household sBake;   // the bake household; dropped at quit (it lives only in the scratch save)
        static int cBaked, cBakeFail, cOutfitMiss;

        public static string Status() { return sPool != null ? "ok entries=" + Entries() + " hash=" + SeedCore.Hex16(sPool.Hash) : sWhy; }
        public static bool Ready { get { return sPool != null; } }
        public static int OutfitMisses { get { return cOutfitMiss; } }

        static int Entries() { int n = 0; foreach (int c in sPool.Count) n += c; return n; }

        // once per world load (SeedSims.OnLoad)
        public static string Open(int pg)
        {
            if (sPg == pg && sPool != null) return Status();
            sPool = null; sPg = pg;
            string text = null;
            try { text = Simulator.LoadXMLString(new ResourceKey(SeedRules.IndexInstance(pg), SeedRules.kTypeXml, 0)); }
            catch (Exception e) { sWhy = "index read " + e.GetType().Name; return sWhy; }
            string why;
            sPool = SeedRules.ParseIndex(text, pg, out why);
            sWhy = sPool == null ? "index " + why : null;
            return Status();
        }

        // the outfit of category c for a member, or null (bucket empty, category not baked, resource missing)
        public static SimOutfit Outfit(SeedCore.Member m, int c)
        {
            if (sPool == null) return null;
            int b = SeedRules.Bucket(m.Stage, m.Gender), i = SeedRules.Pick(sPool, m.Stage, m.Gender, m.Looks);
            if (i < 0 || (sPool.Cats[b] & (1 << c)) == 0) return null;
            try
            {
                SimOutfit o = new SimOutfit(new ResourceKey(SeedRules.PoolInstance(sPg, b, i, c), sPool.Type, sPool.Group));
                if (o.IsValid) return o;
            }
            catch (Exception) { }
            cOutfitMiss++;
            return null;
        }

        public static OutfitCategories Category(int c)
        {
            switch (c)
            {
                case 0: return OutfitCategories.Everyday;
                case 1: return OutfitCategories.Formalwear;
                case 2: return OutfitCategories.Sleepwear;
                case 3: return OutfitCategories.Swimwear;
                default: return OutfitCategories.Athletic;
            }
        }

        static CASAgeGenderFlags Age(int stage)
        {
            switch (stage)
            {
                case 0: return CASAgeGenderFlags.Baby;
                case 1: return CASAgeGenderFlags.Toddler;
                case 2: return CASAgeGenderFlags.Child;
                case 3: return CASAgeGenderFlags.Teen;
                case 4: return CASAgeGenderFlags.YoungAdult;
                case 5: return CASAgeGenderFlags.Adult;
                default: return CASAgeGenderFlags.Elder;
            }
        }

        // harness: bake perSlot Sims per bucket (1..SeedRules.kMaxPerBucket). Returns the count baked, -1 off.
        // Log: "atlas:seed looks bake b=<k> i=<n> cat=<c> key=<type>:<group>:<instance>" per outfit, then a done line.
        public static int Bake(int perSlot)
        {
            if (!SeedSims.Switch("SeedLooksBake")) { SeedSims.Say("atlas:seed looks bake refused: SeedLooksBake=0"); return -1; }
            if (perSlot < 1 || perSlot > SeedRules.kMaxPerBucket) { SeedSims.Say("atlas:seed looks bake refused: perSlot " + perSlot); return -1; }
            if (sBake == null) { sBake = Household.Create(); sBake.SetName("AtlasLooksBake"); }
            for (int b = 0; b < SeedRules.kBuckets; b++)
                for (int i = 0; i < perSlot; i++)
                {
                    try
                    {
                        SimDescription d = Genetics.MakeSim(Age(b / 2), b % 2 == 0 ? CASAgeGenderFlags.Male : CASAgeGenderFlags.Female, GameUtils.GetCurrentWorld(), uint.MaxValue);
                        if (d == null) { cBakeFail++; continue; }
                        sBake.AddSilent(d);
                        d.OnHouseholdChanged(sBake, false);
                        for (int c = 0; c < SeedRules.kCats.Length; c++)
                        {
                            OutfitCategories cat = Category(c);
                            if (d.GetOutfitCount(cat) < 1) continue;
                            ResourceKey k = d.GetOutfit(cat, 0).Key;
                            SeedSims.Say("atlas:seed looks bake b=" + b + " i=" + i + " cat=" + c + " key=" + k.TypeId.ToString("x8") + ":" + k.GroupId.ToString("x8") + ":" + k.InstanceId.ToString("x16"));
                        }
                        cBaked++;
                    }
                    catch (Exception e) { cBakeFail++; SeedSims.Say("atlas:seed looks bake ERROR b=" + b + " i=" + i + ": " + e.GetType().Name + " " + e.Message); }
                }
            SeedSims.Say("atlas:seed looks bake done perSlot=" + perSlot + " sims=" + cBaked + " fail=" + cBakeFail + ": save the game now, then tools/looks-pool.ts");
            return cBaked;
        }

        public static void Quit() { sBake = null; sPool = null; sPg = -1; sWhy = "not read"; }

        public static string Counters() { return "looksBaked=" + cBaked + " looksBakeFail=" + cBakeFail + " looksMiss=" + cOutfitMiss; }
    }
}
