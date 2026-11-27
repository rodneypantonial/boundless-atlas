// Pure parts of the townie-pool class (b) sites of the far description store (docs/045 §8.2, FarDescSitesTownie.cs):
// the superset facet filters, the stored-household word (funds and blood-relation roots), the virtual-home window and
// weights, the zombie draw with replacement and the role scan from a random start. No game types: the offline self-test
// (tools/selftest/fardesc/FarDescTestTownie.cs) compiles this file with FarDescCore.cs.
// A filter only names what EA's rule rejects for certain from a facet row (superset: never refuses a Sim EA would take).
using System;
using System.Collections.Generic;

namespace Atlas
{
    public static class FarDescRulesTownie
    {
        // CASAgeGenderFlags [verified, decompiled enum]
        public const uint kHuman = 0x100, kTeenUp = 0x78, kYoungAdultUp = 0x70, kYoungAdultOrAdult = 0x30;

        // facet flag bit 15: EA's "valid for any role" test held at evict (Role.IsSimValidForAnyRole on the description;
        // a stored Sim has no Sim object, no role and a townie household, and nothing it reads changes while stored)
        public const int kFRoleValid = 0x8000;

        static FarDescCore.FacetFilter Human(uint ages)
        {
            FarDescCore.FacetFilter f = new FarDescCore.FacetFilter();
            f.SpeciesIs = kHuman; f.AgeGenderSpeciesAny = ages;
            return f;
        }

        // ShowStage performer: human, young adult or older
        public static FarDescCore.FacetFilter Performer() { return Human(kYoungAdultUp); }
        // roommate: human, young adult or older, not pregnant; gender 1 = male only, 2 = female only, 0 = either
        public static FarDescCore.FacetFilter Roommate(int gender)
        {
            FarDescCore.FacetFilter f = Human(kYoungAdultUp);
            f.FlagsNone = FarDescCore.kFPregnant;
            if (gender == 1) f.FlagsNone |= FarDescCore.kFFemale; else if (gender == 2) f.FlagsAll = FarDescCore.kFFemale;
            return f;
        }
        // show NPC fallback and full-moon zombie: human, teen or older
        public static FarDescCore.FacetFilter TeenUpHuman() { return Human(kTeenUp); }
        // active chef: human, young adult or adult, no occupation
        public static FarDescCore.FacetFilter Chef() { FarDescCore.FacetFilter f = Human(kYoungAdultOrAdult); f.FlagsNone = FarDescCore.kFEmployed; return f; }
        // resort wedding couple: human, young adult or older, not pregnant
        public static FarDescCore.FacetFilter Wedding() { FarDescCore.FacetFilter f = Human(kYoungAdultUp); f.FlagsNone = FarDescCore.kFPregnant; return f; }
        // wedding guest fallback: young adult or older, any species
        public static FarDescCore.FacetFilter YoungAdultUp() { FarDescCore.FacetFilter f = new FarDescCore.FacetFilter(); f.AgeGenderSpeciesAny = kYoungAdultUp; return f; }

        // ---- stored-household word (facet w1; a stored Sim never has a home lot, so the home-lot word is free) ----
        //   low 32: the household's family funds at evict (the virtual-home rank key); high 32: blood-relation root bits
        public static ulong PackW1(int funds, uint roots) { return (uint)funds | (ulong)roots << 32; }
        public static int Funds(ulong w1) { return (int)(uint)w1; }
        public static uint Roots(ulong w1) { return (uint)(w1 >> 32); }

        // Blood relation (Genealogy.IsBloodRelated: ancestor, sibling, sibling of an ancestor, children of siblings) always
        // shares a node of {self + natural ancestors} on both sides [verified: every case reads natural-parent and child
        // lists, which EA edits only in pairs]; that node's topmost ancestors are topmost ancestors of both. So two Sims
        // whose root bit sets do not meet are not blood related. Root ids hash to one of 32 bits; unknown = every bit.
        public const uint kAllRoots = 0xFFFFFFFFu;
        public static uint RootBits(IList<ulong> rootIds)
        {
            if (rootIds == null || rootIds.Count == 0) return kAllRoots;
            uint b = 0;
            foreach (ulong id in rootIds) { if (id == 0) return kAllRoots; b |= 1u << (int)(FarDescCore.M(id) & 31); }
            return b;
        }
        public static bool MayBeBloodRelated(uint a, uint b) { return (a & b) != 0; }

        // ---- virtual home (Household.FindSuitableVirtualHome): the funds-order window ----

        // the window of lot indices around rank among count townie households (EA's integer arithmetic)
        public static void OptimalWindow(int rank, int count, int lots, out int min, out int max)
        {
            min = rank > 0 ? (rank - 1) * lots / count : 0;
            max = rank < count - 1 ? (rank + 1) * lots / count : lots - 1;
        }

        // ---- full-moon zombie (LunarCycleManager.PossiblySpawnZombie): draws with replacement, 101 tests at most ----

        public const int kZombieTries = 101;
        public interface IDrawSource { int Rand(int n); bool Accept(int index); }

        // Spec: up to tries uniform draws with replacement over n (a one-item list takes no draw), the first accepted
        // index wins; -1 when every try is refused. Over the joined list (resident townies, then stored Sims) this gives
        // EA's odds.
        public static int DrawWithReplacement(int n, IDrawSource src, int tries)
        {
            if (n < 1) return -1;
            for (int i = 0; i < tries; i++)
            {
                int k = n == 1 ? 0 : src.Rand(n);
                if (src.Accept(k)) return k;
            }
            return -1;
        }

        // ---- role scan (RoleManagerTask.FillInWorldRole): from a random start, the first good candidate ----

        public const int kScanSkip = 0, kScanDrop = 1, kScanTake = 2;
        public interface IScanSource { int Classify(int index); }  // kScanSkip, kScanDrop (EA removes it from the list), kScanTake

        // n candidates, start = EA's draw; the taken index or -1; drop gets every index EA removes (the taken one too)
        public static int Scan(int n, int start, IScanSource src, List<int> drop)
        {
            for (int i = 0; i < n; i++)
            {
                int idx = (i + start) % n;
                int c = src.Classify(idx);
                if (c == kScanDrop) drop.Add(idx);
                else if (c == kScanTake) { drop.Add(idx); return idx; }
            }
            return -1;
        }

        // ---- the wedding's narrowed reads (FarDescSitesTownie.WeddingRead): which part of the pre-drawn wedding a townie
        // read gets, by the read's predicate and how far the wedding got. Reads the plan does not expect get kNone (EA's
        // read then runs unchanged). ----
        public const int kReadCanWed = 0, kReadRelated = 1, kReadYoung = 2, kReadOther = -1;
        public const int kWedNone = 0, kWedDraw = 1, kWedRelatives = 2, kWedEmpty = 3, kWedFallback = 4;
        public static int WeddingStep(ref int step, int read)
        {
            if (read == kReadCanWed && step == 0) { step = 1; return kWedDraw; }
            if (read == kReadRelated && step == 1) { step = 2; return kWedRelatives; }
            if (read == kReadRelated && step == 2) { step = 3; return kWedEmpty; }
            if (read == kReadYoung && step >= 2) return kWedFallback;
            return kWedNone;
        }

        // A narrowed read armed for one call: the first Take gets the value and clears it; Disarm at the end of the
        // wrapped body clears it and says whether it was never taken (counted mhNarrowUnused).
        public sealed class OneShot<T>
        {
            T mValue; bool mArmed;
            public void Arm(T v) { mValue = v; mArmed = true; }
            public bool Take(out T v) { v = mValue; bool was = mArmed; mArmed = false; mValue = default(T); return was; }
            public bool Disarm() { bool unused = mArmed; mArmed = false; mValue = default(T); return unused; }
            public bool Armed { get { return mArmed; } }
        }
    }
}
