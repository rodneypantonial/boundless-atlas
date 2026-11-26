using System;
using System.Collections.Generic;
using Atlas;

// Offline checks of the Townie class (b) site rules (mods/atlas/src/FarDescRulesTownie.cs, docs/045 §8.2).
static partial class FarDescTest
{
    static void Townie()
    {
        Check(FarDescCore.CompareStoreOrder(5, 9, 3, 6, 1, 0) < 0 && FarDescCore.CompareStoreOrder(5, 2, 9, 5, 3, 0) < 0
            && FarDescCore.CompareStoreOrder(5, 2, 1, 5, 2, 4) < 0 && FarDescCore.CompareStoreOrder(5, 2, 4, 5, 2, 4) == 0
            && FarDescCore.CompareStoreOrder(7, 1, 0, 5, 9, 9) > 0, "store order: eviction stamp, then group, then place in the group");
        TownieFilters(); TownieWord(); TownieWindow(); TownieZombie(); TownieScan(); TownieStoreSort(); TownieWedding(); TownieOneShot();
    }

    static FarDescCore.Facets Row(uint ageGenderSpecies, int flags)
    {
        FarDescCore.Facets f = new FarDescCore.Facets(); f.AgeGenderSpecies = ageGenderSpecies; f.Flags = flags; return f;
    }

    // each filter against EA's rule written over the same fields: never refuses a row the rule takes (superset), and
    // refuses the rows the rule refuses for certain
    static void TownieFilters()
    {
        uint[] ages = { 1, 2, 4, 8, 0x10, 0x20, 0x40 };
        uint[] species = { 0x100, 0x200, 0x300, 0x400, 0x800 };
        uint[] genders = { 0x1000, 0x2000 };
        int[] flags = { 0, FarDescCore.kFPregnant, FarDescCore.kFEmployed, FarDescCore.kFFemale, FarDescCore.kFPregnant | FarDescCore.kFFemale };
        bool super = true, exact = true;
        foreach (uint a in ages) foreach (uint s in species) foreach (uint g in genders) foreach (int fl in flags)
        {
            FarDescCore.Facets r = Row(a | s | g, fl);
            bool human = s == 0x100, yaUp = a >= 0x10, teenUp = a >= 8, preg = (fl & FarDescCore.kFPregnant) != 0, fem = (fl & FarDescCore.kFFemale) != 0;
            bool[] ea = { human && yaUp, human && yaUp && !preg && !fem, human && yaUp && !preg && fem, human && yaUp && !preg, human && teenUp,
                human && (a == 0x10 || a == 0x20) && (fl & FarDescCore.kFEmployed) == 0, human && yaUp && !preg, yaUp };
            FarDescCore.FacetFilter[] fs = { FarDescRulesTownie.Performer(), FarDescRulesTownie.Roommate(1), FarDescRulesTownie.Roommate(2), FarDescRulesTownie.Roommate(0),
                FarDescRulesTownie.TeenUpHuman(), FarDescRulesTownie.Chef(), FarDescRulesTownie.Wedding(), FarDescRulesTownie.YoungAdultUp() };
            for (int i = 0; i < fs.Length; i++)
            {
                bool acc = fs[i].Accepts(r);
                if (ea[i] && !acc) super = false;
                if (!ea[i] && acc) exact = false;  // these rules are fully decided by the row's fields
            }
        }
        Check(super, "townie filters never refuse a row EA's rule takes");
        Check(exact, "townie filters refuse every row EA's rule refuses on the row's own fields");
    }

    static void TownieWord()
    {
        ulong w = FarDescRulesTownie.PackW1(-123456, 0xA5A5A5A5u);
        Check(FarDescRulesTownie.Funds(w) == -123456 && FarDescRulesTownie.Roots(w) == 0xA5A5A5A5u, "w1 packs funds and root bits");
        Check(FarDescRulesTownie.Funds(FarDescRulesTownie.PackW1(int.MaxValue, 0)) == int.MaxValue, "w1 funds at the int limit");
        Check(FarDescRulesTownie.RootBits(null) == FarDescRulesTownie.kAllRoots && FarDescRulesTownie.RootBits(new ulong[] { 5, 0 }) == FarDescRulesTownie.kAllRoots,
            "unknown roots take every bit");
        uint a = FarDescRulesTownie.RootBits(new ulong[] { 11, 12 }), b = FarDescRulesTownie.RootBits(new ulong[] { 12, 99 });
        Check(FarDescRulesTownie.MayBeBloodRelated(a, b), "a shared root always meets");
        bool all = true;
        for (ulong x = 1; x < 400; x++) for (ulong y = 1; y < 40; y++)
            if (!FarDescRulesTownie.MayBeBloodRelated(FarDescRulesTownie.RootBits(new ulong[] { x, 1000 + y }), FarDescRulesTownie.RootBits(new ulong[] { 2000 + y, x }))) all = false;
        Check(all, "shared roots meet in every pair");
        int miss = 0;
        for (ulong x = 1; x <= 1000; x++) if (!FarDescRulesTownie.MayBeBloodRelated(FarDescRulesTownie.RootBits(new ulong[] { x }), FarDescRulesTownie.RootBits(new ulong[] { x + 5000 }))) miss++;
        Check(miss > 900, "unrelated single roots are mostly told apart (" + miss + " of 1000)");
    }

    static void TownieWindow()
    {
        int min, max;
        FarDescRulesTownie.OptimalWindow(0, 10, 20, out min, out max); Check(min == 0 && max == 2, "window of the poorest: 0..2");
        FarDescRulesTownie.OptimalWindow(9, 10, 20, out min, out max); Check(min == 16 && max == 19, "window of the richest: 16..19");
        FarDescRulesTownie.OptimalWindow(4, 10, 20, out min, out max); Check(min == 6 && max == 10, "window in the middle: 6..10");
        FarDescRulesTownie.OptimalWindow(0, 1, 5, out min, out max); Check(min == 0 && max == 4, "one household: every lot");
    }

    sealed class ZSource : FarDescRulesTownie.IDrawSource
    {
        public int[] Seq; public int At, Draws, Tests; public bool[] Ok;
        public int Rand(int n) { Draws++; return Seq[At++ % Seq.Length] % n; }
        public bool Accept(int k) { Tests++; return Ok[k]; }
    }

    static void TownieZombie()
    {
        ZSource s = new ZSource(); s.Seq = new int[] { 0, 1, 2 }; s.Ok = new bool[] { false, false, true };
        Check(FarDescRulesTownie.DrawWithReplacement(3, s, 101) == 2 && s.Draws == 3 && s.Tests == 3, "draws until the first accepted");
        s = new ZSource(); s.Seq = new int[] { 0 }; s.Ok = new bool[] { false, false };
        Check(FarDescRulesTownie.DrawWithReplacement(2, s, 101) == -1 && s.Tests == 101 && s.Draws == 101, "101 tries at most, then give up");
        s = new ZSource(); s.Seq = new int[] { 0 }; s.Ok = new bool[] { true };
        Check(FarDescRulesTownie.DrawWithReplacement(1, s, 101) == 0 && s.Draws == 0, "a one-item list takes no draw");
        Check(FarDescRulesTownie.DrawWithReplacement(0, s, 101) == -1, "an empty list gives up");
        // exact odds by enumeration: n = 3 with one valid, 2 tries: P(success) = 1 - (2/3)^2
        int found = 0, total = 0;
        for (int d0 = 0; d0 < 3; d0++) for (int d1 = 0; d1 < 3; d1++) for (int d2 = 0; d2 < 3; d2++)
        {
            ZSource e = new ZSource(); e.Seq = new int[] { d0, d1, d2 }; e.Ok = new bool[] { false, true, false };
            total++; if (FarDescRulesTownie.DrawWithReplacement(3, e, 2) == 1) found++;
        }
        Check(found * 9 == total * 5, "success odds with 2 tries: 5/9 (" + found + "/" + total + ")");
    }

    sealed class SSource : FarDescRulesTownie.IScanSource
    {
        public int[] Kind;
        public int Classify(int i) { return Kind[i]; }
    }

    static void TownieScan()
    {
        SSource s = new SSource(); s.Kind = new int[] { FarDescRulesTownie.kScanDrop, FarDescRulesTownie.kScanSkip, FarDescRulesTownie.kScanTake, FarDescRulesTownie.kScanTake };
        List<int> drop = new List<int>();
        Check(FarDescRulesTownie.Scan(4, 3, s, drop) == 3 && drop.Count == 1 && drop[0] == 3, "a take at the start ends the scan");
        drop.Clear();
        Check(FarDescRulesTownie.Scan(4, 0, s, drop) == 2 && drop.Count == 2 && drop[0] == 0 && drop[1] == 2, "drops on the way, then the take");
        drop.Clear();
        s.Kind = new int[] { FarDescRulesTownie.kScanSkip, FarDescRulesTownie.kScanDrop };
        Check(FarDescRulesTownie.Scan(2, 1, s, drop) == -1 && drop.Count == 1 && drop[0] == 1, "nothing good: -1, drops kept");
        // EA's odds: a good Sim is taken from every start after the previous good one, wrapping (gap rule)
        s.Kind = new int[] { FarDescRulesTownie.kScanSkip, FarDescRulesTownie.kScanTake, FarDescRulesTownie.kScanSkip, FarDescRulesTownie.kScanSkip, FarDescRulesTownie.kScanTake };
        int[] hits = new int[5];
        for (int st = 0; st < 5; st++) { drop.Clear(); hits[FarDescRulesTownie.Scan(5, st, s, drop)]++; }
        Check(hits[1] == 2 && hits[4] == 3, "gap rule: index 1 from starts 0-1, index 4 from starts 2-4");
    }


    // the store order as FarDesc.FarSimIds sorts it: (eviction stamp, group, place); members of one group keep their place order
    static void TownieStoreSort()
    {
        long[] stamp = { 9, 5, 5, 5, 5, 7 }; ulong[] grp = { 1, 8, 3, 3, 3, 2 }; int[] place = { 0, 0, 2, 0, 1, 0 };
        List<int> ids = new List<int>(new int[] { 0, 1, 2, 3, 4, 5 });
        ids.Sort(delegate(int a, int b) { return FarDescCore.CompareStoreOrder(stamp[a], grp[a], place[a], stamp[b], grp[b], place[b]); });
        Check(string.Join(",", ids.ConvertAll(delegate(int i) { return i.ToString(); }).ToArray()) == "3,4,2,1,5,0",
            "store sort: tick 5 first (group 3 by place 0,1,2, then group 8), tick 7, tick 9");
    }

    // the wedding's read plan: draw at the first can-wed read, relatives at the first related read, empty at the second,
    // fallback guests at every young-adult read after that; anything else runs EA's read unchanged
    static void TownieWedding()
    {
        int R = FarDescRulesTownie.kReadRelated, C = FarDescRulesTownie.kReadCanWed, Y = FarDescRulesTownie.kReadYoung, O = FarDescRulesTownie.kReadOther;
        int step = 0; List<int> got = new List<int>();
        foreach (int read in new int[] { O, Y, R, C, O, C, R, Y, R, R, Y, Y }) got.Add(FarDescRulesTownie.WeddingStep(ref step, read));
        int N = FarDescRulesTownie.kWedNone;
        int[] want = { N, N, N, FarDescRulesTownie.kWedDraw, N, N, FarDescRulesTownie.kWedRelatives, FarDescRulesTownie.kWedFallback,
            FarDescRulesTownie.kWedEmpty, N, FarDescRulesTownie.kWedFallback, FarDescRulesTownie.kWedFallback };
        bool ok = got.Count == want.Length;
        for (int i = 0; ok && i < want.Length; i++) ok = got[i] == want[i];
        Check(ok && step == 3, "wedding reads: draw once, relatives once, then empty once, fallback per young read; early or repeated reads untouched");
        step = 0;
        Check(FarDescRulesTownie.WeddingStep(ref step, Y) == N && FarDescRulesTownie.WeddingStep(ref step, R) == N && step == 0,
            "wedding reads: no young or related narrowing before the first can-wed read");
    }

    // a narrowed read is served once, and an unserved one is reported at the end of the wrapped body
    static void TownieOneShot()
    {
        FarDescRulesTownie.OneShot<int> s = new FarDescRulesTownie.OneShot<int>();
        int v;
        Check(!s.Take(out v) && !s.Disarm(), "one-shot: nothing armed, nothing taken, nothing unused");
        s.Arm(3);
        Check(s.Take(out v) && v == 3 && !s.Take(out v) && v == 0 && !s.Disarm(), "one-shot: armed value taken once, the next read gets EA's list");
        s.Arm(1);
        Check(s.Armed && s.Disarm() && !s.Armed && !s.Take(out v), "one-shot: an untaken read reports unused at disarm and is gone after");
        FarDescRulesTownie.OneShot<string> h = new FarDescRulesTownie.OneShot<string>();
        h.Arm("site"); string w;
        Check(h.Take(out w) && w == "site" && !h.Disarm(), "one-shot: household narrowing taken by the one read");
    }
}
