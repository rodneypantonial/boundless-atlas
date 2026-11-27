using System;
using System.Collections.Generic;
using Atlas;

// Offline self-check of mods/atlas/src/FarDescCore.cs (docs/045 MH-0..MH-9): facet rows, the superset filter (never
// rejects a row the site's own test accepts), the rejection draw (exact odds on every small pool, frequency on a large
// one: C-045-6), the related set and far groups, the record frame, the move gate, the closed forms, reason texts.
static partial class FarDescTest
{
    static int sChecks, sFails;
    static void Check(bool ok, string what) { sChecks++; if (!ok) { sFails++; if (sFails < 40) Console.WriteLine("FAIL " + what); } }

    static int Main()
    {
        Facets(); Filter(); PickExact(); PickFrequency(); PickCounts(); Related(); RecordFrame(); Gate(); Closed(); Texts(); Species(); Townie(); Career(); Demo();
        Console.WriteLine("fardesc selftest: " + (sFails == 0 ? "PASS" : "FAIL") + " (" + sChecks + " checks, " + sFails + " failed)");
        return sFails == 0 ? 0 : 1;
    }

    // species is a value (Cat = Human | Horse): SpeciesIs compares the whole species field (EA CASAgeGenderFlags)
    static void Species()
    {
        FarDescCore.FacetFilter human = new FarDescCore.FacetFilter(); human.SpeciesIs = 0x100;
        FarDescCore.Facets h = new FarDescCore.Facets(); h.AgeGenderSpecies = 0x100 | 0x20 | 0x1000;
        FarDescCore.Facets cat = new FarDescCore.Facets(); cat.AgeGenderSpecies = 0x300 | 0x20 | 0x2000;
        Check(human.Accepts(h) && !human.Accepts(cat), "species: human filter takes a human, refuses a cat");
        Check(new FarDescCore.FacetFilter().Accepts(cat), "species: no filter takes everything");
    }

    // splitmix64 test stream (never EA's)
    sealed class Rng
    {
        ulong s;
        public Rng(ulong seed) { s = seed; }
        public ulong Next() { s += 0x9E3779B97F4A7C15UL; return FarDescCore.M(s - 0x9E3779B97F4A7C15UL + 0x9E3779B97F4A7C15UL); }
        public int Below(int n) { return (int)(((Next() >> 32) * (ulong)(uint)n) >> 32); }
    }

    static FarDescCore.Facets RandomFacets(Rng r)
    {
        FarDescCore.Facets f = new FarDescCore.Facets();
        f.Id = r.Next() | 1; f.HomeLot = r.Next(); f.Stamp = (long)(r.Next() >> 2);
        f.AgeGenderSpecies = (1u << r.Below(7)) | (r.Below(2) == 0 ? 0x1000u : 0x2000u) | (0x100u << r.Below(4));
        f.Occult = r.Below(3) == 0 ? (uint)(1 << r.Below(12)) : 0;
        f.CareerKey = r.Below(2) == 0 ? 0 : FarDescCore.Key32("Career" + r.Below(6));
        f.CareerLevel = f.CareerKey == 0 ? 0 : 1 + r.Below(10);
        f.Celebrity = r.Below(6); f.Flags = (int)(r.Next() & 0xFFF);
        f.World = FarDescCore.Key32("World" + r.Below(3)); f.HouseholdKey = (uint)r.Next();
        for (int i = 0, n = r.Below(6); i < n; i++) FarDescCore.SetTrait(ref f, (ulong)r.Below(64) + 1000);
        return f;
    }

    static bool Same(FarDescCore.Facets a, FarDescCore.Facets b)
    {
        return a.Id == b.Id && a.HomeLot == b.HomeLot && a.Traits0 == b.Traits0 && a.Traits1 == b.Traits1 && a.AgeGenderSpecies == b.AgeGenderSpecies
            && a.Occult == b.Occult && a.CareerKey == b.CareerKey && a.CareerLevel == b.CareerLevel && a.Celebrity == b.Celebrity && a.Flags == b.Flags
            && a.World == b.World && a.HouseholdKey == b.HouseholdKey && a.Stamp == b.Stamp;
    }

    static void Facets()
    {
        Rng r = new Rng(1);
        ulong[] row = new ulong[FarDescCore.kFacetWords * 2];
        bool all = true;
        for (int i = 0; i < 2000; i++)
        {
            FarDescCore.Facets f = RandomFacets(r);
            FarDescCore.Pack(f, row, 8);
            all &= Same(f, FarDescCore.Unpack(row, 8));
        }
        Check(all, "facet row round trip (2000 rows)");
        Check(FarDescCore.kFacetWords * 8 == FarDescCore.kFacetBytes && FarDescCore.kFacetBytes == 64, "facet row is 64 bytes");
        FarDescCore.Facets c = new FarDescCore.Facets(); c.CareerLevel = 999; c.Celebrity = -3;
        FarDescCore.Pack(c, row, 0);
        FarDescCore.Facets u = FarDescCore.Unpack(row, 0);
        Check(u.CareerLevel == 255 && u.Celebrity == 0, "level and celebrity are clamped to a byte");
        FarDescCore.Facets t = new FarDescCore.Facets();
        for (ulong g = 1; g < 400; g += 7) FarDescCore.SetTrait(ref t, g);
        bool may = true;
        for (ulong g = 1; g < 400; g += 7) may &= FarDescCore.MayHaveTrait(t, g);
        Check(may, "every set trait reads back as possible");
        Check(FarDescCore.Key32(null) == 0 && FarDescCore.Key32("") == 0 && FarDescCore.Key32("a") != 0, "Key32 0 only for empty");
    }

    // A site's own test as a conjunction over Sim attributes, and the filter derived from it the way FarDesc's site
    // table derives one (every constrained field relaxed or kept, never tightened).
    sealed class SiteTest
    {
        public uint Ages, Genders, Species, OccultAny, OccultNone, Career, World; public int LevelMin = 0, LevelMax = 255, CelebMin, FlagsAll, FlagsNone;
        public ulong Trait; public ulong TraitNone; public int LiveOnly;  // LiveOnly: a part no facet holds (live state), ~1/3 reject
        public bool Accept(FarDescCore.Facets f, ulong[] liveTraits, int live)
        {
            if (Ages != 0 && (f.AgeGenderSpecies & Ages) == 0) return false;
            if (Genders != 0 && (f.AgeGenderSpecies & Genders) == 0) return false;
            if (Species != 0 && (f.AgeGenderSpecies & Species) == 0) return false;
            if (OccultAny != 0 && (f.Occult & OccultAny) == 0) return false;
            if ((f.Occult & OccultNone) != 0) return false;
            if (Career != 0 && f.CareerKey != Career) return false;
            if (f.CareerLevel < LevelMin || f.CareerLevel > LevelMax || f.Celebrity < CelebMin) return false;
            if ((f.Flags & FlagsAll) != FlagsAll || (f.Flags & FlagsNone) != 0) return false;
            if (World != 0 && f.World != World) return false;
            if (Trait != 0 && Array.IndexOf(liveTraits, Trait) < 0) return false;
            if (TraitNone != 0 && Array.IndexOf(liveTraits, TraitNone) >= 0) return false;
            if (LiveOnly != 0 && live % 3 == 0) return false;
            return true;
        }
        public FarDescCore.FacetFilter Filter()
        {
            FarDescCore.FacetFilter x = new FarDescCore.FacetFilter();
            x.AgeGenderSpeciesAny = Ages | Genders | Species;
            x.OccultAny = OccultAny; x.OccultNone = OccultNone; x.CareerKey = Career; x.World = World;
            x.CareerLevelMin = LevelMin; x.CareerLevelMax = LevelMax; x.CelebrityMin = CelebMin; x.FlagsAll = FlagsAll; x.FlagsNone = FlagsNone;
            if (Trait != 0) x.TraitsAny = new ulong[] { Trait };
            if (TraitNone != 0) x.TraitsNone = new ulong[] { TraitNone };
            return x;
        }
    }

    static void Filter()
    {
        Rng r = new Rng(7);
        int accepted = 0, filteredOut = 0, wrongRejects = 0;
        for (int s = 0; s < 300; s++)
        {
            SiteTest t = new SiteTest();
            if (r.Below(2) == 0) t.Ages = (uint)(1 + r.Below(127));
            if (r.Below(3) == 0) t.Genders = r.Below(2) == 0 ? 0x1000u : 0x2000u;
            if (r.Below(3) == 0) t.Species = 0x100u << r.Below(4);
            if (r.Below(4) == 0) t.OccultAny = (uint)(1 << r.Below(12));
            if (r.Below(4) == 0) t.OccultNone = (uint)(1 << r.Below(12));
            if (r.Below(3) == 0) t.Career = FarDescCore.Key32("Career" + r.Below(6));
            if (r.Below(3) == 0) { t.LevelMin = r.Below(5); t.LevelMax = t.LevelMin + r.Below(8); }
            if (r.Below(4) == 0) t.CelebMin = r.Below(4);
            if (r.Below(3) == 0) t.FlagsAll = 1 << r.Below(12);
            if (r.Below(3) == 0) t.FlagsNone = 1 << r.Below(12);
            if (r.Below(4) == 0) t.World = FarDescCore.Key32("World" + r.Below(3));
            if (r.Below(3) == 0) t.Trait = (ulong)r.Below(64) + 1000;
            if (r.Below(3) == 0) t.TraitNone = (ulong)r.Below(64) + 1000;
            t.LiveOnly = r.Below(2);
            FarDescCore.FacetFilter x = t.Filter();
            for (int i = 0; i < 200; i++)
            {
                Rng rr = new Rng((ulong)(s * 1000 + i + 5));
                FarDescCore.Facets f = RandomFacets(rr);
                // the live trait list the row was built from (same draws as RandomFacets' trait loop is not exposed: rebuild)
                ulong[] traits = new ulong[r.Below(6)];
                FarDescCore.Facets g = f; g.Traits0 = 0; g.Traits1 = 0;
                for (int k = 0; k < traits.Length; k++) { traits[k] = (ulong)r.Below(64) + 1000; FarDescCore.SetTrait(ref g, traits[k]); }
                int live = r.Below(1000);
                bool ea = t.Accept(g, traits, live), fx = x.Accepts(g);
                if (ea) accepted++;
                if (!fx) filteredOut++;
                if (ea && !fx) wrongRejects++;
            }
        }
        Check(wrongRejects == 0, "superset filter never rejects a row the site's test accepts (" + wrongRejects + " wrong of " + accepted + " accepted)");
        Check(accepted > 1000 && filteredOut > 1000, "filter test exercised both sides (accepted " + accepted + ", filtered " + filteredOut + ")");
    }

    // Exact odds: every Rand outcome enumerated with weight 1/n; the probability of each final pick must be exactly
    // 1/|valid| for valid candidates and 0 for the rest, for every pool of up to 7 candidates (resident and far split
    // every way) and every valid set.
    sealed class EnumSource : FarDescCore.IPickSource
    {
        public int[] Choices; public int Depth; public int Valid; public int Resident; public List<ulong> Far;
        public int Rand(int n) { return Choices[Depth++]; }
        public bool AcceptResident(int i) { return (Valid & (1 << i)) != 0; }
        public bool AcceptFar(ulong id) { return (Valid & (1 << (Resident + (int)id - 1))) != 0; }
    }

    static void Explore(int resident, List<ulong> far, int valid, int[] path, int depth, double p, double[] prob, ref int maxDepth)
    {
        int total = resident + far.Count;
        // replay the path to see whether it ends; n at this depth = total - depth
        EnumSource src = new EnumSource { Choices = path, Valid = valid, Resident = resident, Far = far };
        int[] scratch = new int[total];
        // try every choice at this depth
        int n = total - depth;
        if (n <= 0) return;
        for (int c = 0; c < n; c++)
        {
            path[depth] = c;
            src.Depth = 0;
            int stop = depth + 1;
            LimitedSource ls = new LimitedSource(src, stop);
            FarDescCore.PickResult r = FarDescCore.Pick(resident, far, ls, scratch);
            if (ls.Overrun) { Explore(resident, far, valid, path, depth + 1, p / n, prob, ref maxDepth); continue; }
            if (r.Found) prob[r.Resident >= 0 ? r.Resident : resident + (int)r.Far - 1] += p / n;
            else prob[total] += p / n;
            if (depth + 1 > maxDepth) maxDepth = depth + 1;
        }
    }

    sealed class LimitedSource : FarDescCore.IPickSource
    {
        readonly EnumSource s; readonly int mLimit; public bool Overrun;
        public LimitedSource(EnumSource src, int limit) { s = src; mLimit = limit; }
        public int Rand(int n) { if (s.Depth >= mLimit) { Overrun = true; return 0; } return s.Rand(n); }
        public bool AcceptResident(int i) { return !Overrun && s.AcceptResident(i); }
        public bool AcceptFar(ulong id) { return !Overrun && s.AcceptFar(id); }
    }

    static void PickExact()
    {
        int pools = 0; double worst = 0;
        for (int total = 0; total <= 6; total++)
            for (int resident = 0; resident <= total; resident++)
            {
                List<ulong> far = new List<ulong>();
                for (int i = 1; i <= total - resident; i++) far.Add((ulong)i);
                for (int valid = 0; valid < 1 << total; valid++)
                {
                    double[] prob = new double[total + 1];
                    int maxDepth = 0;
                    if (total == 0) prob[0] = 1;
                    else ExploreSafe(resident, far, valid, prob, ref maxDepth);
                    int nv = 0; for (int i = 0; i < total; i++) if ((valid & (1 << i)) != 0) nv++;
                    for (int i = 0; i < total; i++)
                    {
                        double want = (valid & (1 << i)) != 0 ? 1.0 / nv : 0.0;
                        worst = Math.Max(worst, Math.Abs(prob[i] - want));
                    }
                    worst = Math.Max(worst, Math.Abs(prob[total] - (nv == 0 ? 1.0 : 0.0)));
                    pools++;
                }
            }
        Check(worst < 1e-12, "exact odds: uniform over the valid candidates of the full pool on " + pools + " pools (worst error " + worst + ")");
    }

    static void ExploreSafe(int resident, List<ulong> far, int valid, double[] prob, ref int maxDepth)
    {
        // the draw sequence with Pick's own removal is a permutation; LimitedSource stops the replay at the depth explored
        int[] path = new int[resident + far.Count + 1];
        Explore(resident, far, valid, path, 0, 1.0, prob, ref maxDepth);
    }

    sealed class FreqSource : FarDescCore.IPickSource
    {
        public Rng R; public bool[] Valid; public int Resident;
        public int Rand(int n) { return R.Below(n); }
        public bool AcceptResident(int i) { return Valid[i]; }
        public bool AcceptFar(ulong id) { return Valid[Resident + (int)id]; }
    }

    static void PickFrequency()
    {
        // 30 resident + 70 far, 37 valid scattered over both: chi-square over 400,000 picks
        const int resident = 30, total = 100, trials = 400000;
        Rng r = new Rng(99);
        bool[] valid = new bool[total];
        int nv = 0;
        for (int i = 0; i < total; i++) { valid[i] = (FarDescCore.M((ulong)i * 31 + 3) & 7) < 3; if (valid[i]) nv++; }
        List<ulong> far = new List<ulong>(); for (int i = 0; i < total - resident; i++) far.Add((ulong)i);
        FreqSource src = new FreqSource { R = r, Valid = valid, Resident = resident };
        int[] scratch = new int[total], hits = new int[total];
        int wrong = 0;
        for (int t = 0; t < trials; t++)
        {
            FarDescCore.PickResult p = FarDescCore.Pick(resident, far, src, scratch);
            int i = p.Resident >= 0 ? p.Resident : resident + (int)p.Far;
            if (!p.Found || !valid[i]) wrong++; else hits[i]++;
        }
        double e = (double)trials / nv, chi = 0;
        for (int i = 0; i < total; i++) if (valid[i]) chi += (hits[i] - e) * (hits[i] - e) / e;
        // df = nv - 1 (about 30-40): 99.9th percentile of chi-square(40) is about 73.4
        Check(wrong == 0, "frequency: every pick valid");
        Check(chi < 73.4, "frequency: chi-square " + chi.ToString("F1") + " over " + nv + " valid candidates below the 99.9% line");
    }

    static void PickCounts()
    {
        FreqSource src = new FreqSource { R = new Rng(3), Valid = new bool[] { false, false, false }, Resident = 1 };
        FarDescCore.PickResult p = FarDescCore.Pick(1, new List<ulong> { 0, 1 }, src, new int[3]);
        Check(!p.Found && p.Draws == 3 && p.FarLoads == 2 && p.FarRejected == 2, "no valid candidate: every candidate drawn once, far loads counted");
        p = FarDescCore.Pick(0, new List<ulong>(), src, new int[1]);
        Check(!p.Found && p.Draws == 0, "empty pool: nothing drawn");
    }

    static int[] Run(FarDescCore.Graph g, int maxGroup, out int[] group, out int groups)
    {
        int[] reason = new int[g.Count]; group = new int[g.Count];
        groups = g.Compute(maxGroup, reason, group);
        return reason;
    }

    static void Related()
    {
        // household H = {1,2} (hh 10); 3 (hh 20) relates to 1; 4 (hh 20) mate of 3; 5 (hh 30) relates to 4;
        // far: 6,7 (hh 40) relate to each other and 6 relates to 8 (hh 50); 9 (hh 60) alone; 11 (hh 70) selected? no:
        // 11 is unknown scope; 12 (hh 80) special; 13 (hh 90) near; 14 (hh 100) has an edge to an unlisted id
        FarDescCore.Graph g = new FarDescCore.Graph();
        g.AddSim(1, 10, FarDescCore.kSimHousehold); g.AddSim(2, 10, FarDescCore.kSimHousehold);
        g.AddSim(3, 20, 0); g.AddSim(4, 20, 0); g.AddSim(5, 30, 0);
        g.AddSim(6, 40, 0); g.AddSim(7, 40, 0); g.AddSim(8, 50, 0); g.AddSim(9, 60, 0);
        g.AddSim(11, 70, FarDescCore.kSimUnknown); g.AddSim(12, 80, 0); g.SpecialHousehold(80);
        g.AddSim(13, 90, FarDescCore.kSimNear); g.AddSim(14, 100, 0); g.AddSim(15, 0, 0); g.AddSim(16, 0, 0);
        g.AddEdge(1, 3, FarDescCore.kEdgeRelationship); g.AddEdge(5, 4, FarDescCore.kEdgeRelationship);
        g.AddEdge(6, 8, FarDescCore.kEdgeGenealogy); g.AddEdge(14, 999, FarDescCore.kEdgeRelationship);
        g.AddEdge(15, 16, FarDescCore.kEdgeUrnstone);
        int[] group; int groups;
        int[] r = Run(g, 64, out group, out groups);
        Func<ulong, int> at = delegate(ulong id) { for (int i = 0; i < g.Count; i++) if (g.Id(i) == id) return i; return -1; };
        Check(r[at(1)] == FarDescCore.kRHousehold && r[at(2)] == FarDescCore.kRHousehold, "household Sims resident");
        Check(r[at(3)] == FarDescCore.kRRelated, "direct relation of the household is related");
        Check(r[at(4)] == FarDescCore.kRHouseholdMate, "a related Sim's household stays together");
        Check(r[at(5)] == FarDescCore.kRPinned, "a Sim with an edge to a resident Sim is pinned");
        Check(r[at(11)] == FarDescCore.kRUnknown && r[at(12)] == FarDescCore.kRSpecial && r[at(13)] == FarDescCore.kRNear, "unknown, special, near resident");
        Check(r[at(14)] == FarDescCore.kRPinned && g.UnknownEdges == 1, "edge to an unlisted holder pins");
        Check(r[at(6)] == 0 && r[at(7)] == 0 && r[at(8)] == 0 && r[at(9)] == 0, "unrelated households are far");
        Check(group[at(6)] == group[at(7)] && group[at(6)] == group[at(8)] && group[at(9)] != group[at(6)], "edges join far groups, mates share a group");
        Check(r[at(15)] == 0 && r[at(16)] == 0 && group[at(15)] == group[at(16)], "household 0 Sims group only by edges");
        Check(groups == 3, "three far groups (6-7-8, 9, 15-16), got " + groups);
        r = Run(g, 2, out group, out groups);
        Check(r[at(6)] == FarDescCore.kRGroupTooBig && group[at(6)] == -1 && r[at(9)] == 0 && groups == 2, "a far group over the cap stays resident");
        FarDescCore.Graph s = new FarDescCore.Graph();
        s.AddSim(1, 10, FarDescCore.kSimSelected); s.AddSim(2, 10, 0); s.AddSim(3, 20, 0); s.AddEdge(2, 3, FarDescCore.kEdgeCoworker);
        r = Run(s, 64, out group, out groups);
        Check(r[0] == FarDescCore.kRSelected && r[1] == FarDescCore.kRHouseholdMate && r[2] == FarDescCore.kRPinned && groups == 0, "selected Sim: its household and relations stay");
        // flags merge when a Sim is added twice
        FarDescCore.Graph d = new FarDescCore.Graph();
        d.AddSim(1, 10, 0); d.AddSim(1, 10, FarDescCore.kSimHousehold);
        r = Run(d, 64, out group, out groups);
        Check(d.Count == 1 && r[0] == FarDescCore.kRHousehold, "a second add merges flags (household wins)");
    }

    static void RecordFrame()
    {
        FarDescCore.Record rec = new FarDescCore.Record { GroupId = 0x1234567890ABCDEFUL, WorldKey = 0xFEDCBA0987654321UL, Stamp = 54000L * 31 + 17 };
        rec.Add(FarDescCore.kSecSims, FarDescCore.U64s(new ulong[] { 5, 7, 9 }));
        ulong[] facets = new ulong[24]; Rng r = new Rng(11);
        for (int i = 0; i < 3; i++) FarDescCore.Pack(RandomFacets(r), facets, i * 8);
        rec.Add(FarDescCore.kSecFacets, FarDescCore.U64s(facets));
        byte[] key = { 1, 2, 3 }, script = new byte[5000]; for (int i = 0; i < script.Length; i++) script[i] = (byte)(i * 7);
        rec.Add(FarDescCore.kSecHousehold, FarDescCore.HouseholdSection(77, key, new ulong[] { 100, 200 }, script));
        rec.Add(FarDescCore.kSecPairs, new byte[0]);
        byte[] b = FarDescCore.Encode(rec);
        int why;
        FarDescCore.Record back = FarDescCore.Decode(b, b.Length, out why);
        Check(back != null && why == 0 && back.GroupId == rec.GroupId && back.WorldKey == rec.WorldKey && back.Stamp == rec.Stamp && back.Tags.Count == 4, "record round trip");
        ulong[] ids = FarDescCore.ToU64s(back != null ? back.First(FarDescCore.kSecSims) : null);
        Check(ids != null && ids.Length == 3 && ids[2] == 9, "Sim id section round trip");
        ulong[] f2 = FarDescCore.ToU64s(back != null ? back.First(FarDescCore.kSecFacets) : null);
        bool same = f2 != null && f2.Length == 24; for (int i = 0; same && i < 24; i++) same = f2[i] == facets[i];
        Check(same, "facet section round trip");
        ulong hh; byte[] k2, s2; ulong[] it;
        bool ok = FarDescCore.ReadHouseholdSection(back != null ? back.First(FarDescCore.kSecHousehold) : null, out hh, out k2, out it, out s2);
        Check(ok && hh == 77 && k2.Length == 3 && it.Length == 2 && it[1] == 200 && s2.Length == 5000 && s2[4999] == unchecked((byte)(4999 * 7)), "household section round trip");
        Check(back != null && back.CountOf(FarDescCore.kSecHousehold) == 1 && back.First(FarDescCore.kSecUpkeep) == null, "section lookup");
        byte[] bad = (byte[])b.Clone(); bad[100] ^= 1;
        Check(FarDescCore.Decode(bad, bad.Length, out why) == null && why == FarDescCore.kMCrc, "one flipped bit fails the CRC");
        Check(FarDescCore.Decode(b, b.Length - 1, out why) == null, "truncated record refused");
        Check(FarDescCore.Decode(null, 0, out why) == null && why == FarDescCore.kMFrame, "null refused");
        byte[] longer = new byte[b.Length + 10]; Buffer.BlockCopy(b, 0, longer, 0, b.Length);
        Check(FarDescCore.Decode(longer, b.Length, out why) != null, "a record in a larger buffer decodes by its length");
        FarDescCore.Record big = new FarDescCore.Record(); big.Add(1, new byte[FarDescCore.kMaxRecordBytes]);
        Check(FarDescCore.Encode(big) == null, "oversize record refused");
        Check(!FarDescCore.ReadHouseholdSection(new byte[] { 1, 2, 3 }, out hh, out k2, out it, out s2), "short household section refused");
        byte[] hs = FarDescCore.HouseholdSection(1, key, new ulong[0], script); hs[9] = 0xFF;
        Check(!FarDescCore.ReadHouseholdSection(hs, out hh, out k2, out it, out s2), "household section with a bad length refused");
        Check(FarDescCore.Crc32(System.Text.Encoding.ASCII.GetBytes("123456789"), 0, 9) == 0xCBF43926u, "CRC-32 check value");
    }

    static void Gate()
    {
        FarDescCore.GateInput ok = new FarDescCore.GateInput { On = true, SimThread = true, Live = true, StoreOk = true };
        Check(FarDescCore.MoveGate(ok) == FarDescCore.kOk, "gate open in live play");
        FarDescCore.GateInput g;
        g = ok; g.On = false; Check(FarDescCore.MoveGate(g) == FarDescCore.kGOff, "gate: off");
        g = ok; g.StoodDown = true; Check(FarDescCore.MoveGate(g) == FarDescCore.kGStoodDown, "gate: stood down");
        g = ok; g.SimThread = false; Check(FarDescCore.MoveGate(g) == FarDescCore.kGNotSimThread, "gate: not the sim thread");
        g = ok; g.Loading = true; Check(FarDescCore.MoveGate(g) == FarDescCore.kGLoading, "gate: loading");
        g = ok; g.Travel = true; Check(FarDescCore.MoveGate(g) == FarDescCore.kGTravel, "gate: travel");
        g = ok; g.Saving = true; Check(FarDescCore.MoveGate(g) == FarDescCore.kGSaving, "gate: saving");
        g = ok; g.Cas = true; Check(FarDescCore.MoveGate(g) == FarDescCore.kGCas, "gate: CAS");
        g = ok; g.Build = true; Check(FarDescCore.MoveGate(g) == FarDescCore.kGBuild, "gate: build");
        g = ok; g.Live = false; Check(FarDescCore.MoveGate(g) == FarDescCore.kGNotLive, "gate: menus (not live)");
        g = ok; g.Paused = true; Check(FarDescCore.MoveGate(g) == FarDescCore.kGPaused, "gate: paused");
        g = ok; g.StoreOk = false; Check(FarDescCore.MoveGate(g) == FarDescCore.kGStore, "gate: store failed");
        g = ok; g.Paused = true; g.Saving = true; Check(FarDescCore.LookupGate(g) == FarDescCore.kOk, "lookup gate: paused mid-save loads inline");
        g = ok; g.Cas = true; g.Live = false; Check(FarDescCore.LookupGate(g) == FarDescCore.kOk, "lookup gate: CAS loads inline");
        g = ok; g.Build = true; Check(FarDescCore.LookupGate(g) == FarDescCore.kOk, "lookup gate: build loads inline");
        g = ok; g.Live = false; Check(FarDescCore.LookupGate(g) == FarDescCore.kGNotLive, "lookup gate: menus still refuse");
        g = ok; g.Loading = true; g.Live = false; Check(FarDescCore.LookupGate(g) == FarDescCore.kOk, "lookup gate: a load loads inline (F18)");
        g = ok; g.Travel = true; g.Live = false; Check(FarDescCore.LookupGate(g) == FarDescCore.kOk, "lookup gate: travel loads inline (F18)");
        g = ok; g.Loading = true; g.StoodDown = true; Check(FarDescCore.LookupGate(g) == FarDescCore.kGStoodDown, "lookup gate: no store key during a load refuses");
        g = ok; g.Travel = true; Check(FarDescCore.MoveGate(g) == FarDescCore.kGTravel, "move gate: travel still refuses moving out");
        Check(FarDescCore.Enable1Refusal() != null && FarDescCore.Enable1Refusal().StartsWith("enable-1-refused") && FarDescCore.Enable1Refusal().Contains("soak") && !FarDescCore.Enable1Refusal().Contains("census"), "Enable=1 refused until the soak; census part dropped (F18)");
        g = ok; g.SimThread = false; Check(FarDescCore.LookupGate(g) == FarDescCore.kGNotSimThread, "lookup gate: another thread refuses");
    }

    static void Closed()
    {
        const long D = FarDescCore.kTicksPerDay, H = FarDescCore.kTicksPerHour;
        Check(FarDescCore.DaysCrossed(0, D, 0) == 1 && FarDescCore.DaysCrossed(1, D, 0) == 1 && FarDescCore.DaysCrossed(0, D - 1, 0) == 0, "days crossed at midnight");
        Check(FarDescCore.DaysCrossed(5 * H, 5 * H + 3 * D, 6 * H) == 3 && FarDescCore.DaysCrossed(7 * H, 7 * H + 3 * D, 6 * H) == 3, "days crossed at 6:00");
        Check(FarDescCore.DaysCrossed(10 * D, 10 * D, 0) == 0 && FarDescCore.DaysCrossed(10 * D, 5 * D, 0) == 0, "no days in an empty or reversed span");
        Check(FarDescCore.WorkDays(0, 7 * D, 0x3E, 9 * H) == 5, "Mon-Fri over one week");
        Check(FarDescCore.WorkDays(0, 14 * D, 0x7F, 9 * H) == 14 && FarDescCore.WorkDays(0, 7 * D, 0, 9 * H) == 0, "every day / no day");
        Check(FarDescCore.WorkDays(9 * H, 9 * H + D, 0x7F, 9 * H) == 1, "start hour on the left edge is not counted, right edge is");
        float l = FarDescCore.DecayDays(50f, 10, delegate(float x) { return -2f; });
        Check(Math.Abs(l - 30f) < 1e-4, "linear decay 10 days");
        l = FarDescCore.DecayDays(5f, 10, delegate(float x) { return -2f; });
        Check(l == 0f, "decay stops at 0");
        l = FarDescCore.DecayDays(50f, 30, delegate(float x) { return x > 40f ? -3f : -1f; });
        Check(Math.Abs(l - 12f) < 1e-4, "state-dependent decay (4 days at -3 to 38, 26 at -1 to 12): " + l);
        Check(FarDescCore.DecayDays(-5f, 3, delegate(float x) { return -1f; }) == -5f, "negative liking does not decay (EA decays only liking above 0)");
    }

    static void Texts()
    {
        Dictionary<string, int> seen = new Dictionary<string, int>();
        int[] codes = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 60, 61, 62 };
        bool unique = true;
        foreach (int c in codes) { string t = FarDescCore.Reason(c); if (seen.ContainsKey(t) || t.StartsWith("code-")) unique = false; seen[t] = c; }
        Check(unique, "every reason code has its own text");
        Dictionary<string, bool> cs = new Dictionary<string, bool>(); bool cu = true;
        foreach (string c in FarDescCore.kCounters) { if (cs.ContainsKey(c) || !c.StartsWith("mh")) cu = false; cs[c] = true; }
        Check(cu, "counter names unique, prefix mh");
    }
}
