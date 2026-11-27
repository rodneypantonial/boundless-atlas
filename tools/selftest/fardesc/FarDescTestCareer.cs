using System;
using System.Collections.Generic;
using Atlas;

// Offline checks of the Career class (b) site rules (mods/atlas/src/FarDescRulesCareer.cs, docs/045 §8.2): the facet
// filters never refuse a row EA's pool rule takes; DrawN accepts exactly the candidates EA's loop over the joined pool
// accepts (every draw sequence enumerated against every order of the pool); NextFrom gives every interleave the same
// probability.
static partial class FarDescTest
{
    static void Career()
    {
        CareerFilters();
        CareerDrawN();
        CareerInterleave();
        CareerStage();
        CareerProfessors();
    }

    static bool HumanAge(FarDescCore.Facets f, uint ages)
    {
        return (f.AgeGenderSpecies & 0xCF00u) == FarDescRulesCareer.kHuman && (f.AgeGenderSpecies & ages & 0x7Fu) != 0;
    }

    static void CareerFilters()
    {
        Rng r = new Rng(0xCA5EE7);
        uint ac = FarDescCore.Key32("AcademicCareer");
        int miss = 0, extra = 0, n = 20000;
        FarDescCore.FacetFilter ya = FarDescRulesCareer.YoungAdultUpFree(), ae = FarDescRulesCareer.AdultElderFree(),
            pr = FarDescRulesCareer.InCareer(ac), kid = FarDescRulesCareer.Kids();
        for (int i = 0; i < n; i++)
        {
            FarDescCore.Facets f = RandomFacets(r);
            if (r.Below(4) == 0) f.CareerKey = ac;
            bool free = (f.Flags & FarDescCore.kFEmployed) == 0, employed = !free;
            bool[] rule = {
                HumanAge(f, 0x70) && free, HumanAge(f, 0x60) && free,
                (f.AgeGenderSpecies & 0xCF00u) == 0x100u && employed && f.CareerKey == ac, (f.AgeGenderSpecies & 0x6u) != 0 };
            bool[] got = { ya.Accepts(f), ae.Accepts(f), pr.Accepts(f), kid.Accepts(f) };
            for (int k = 0; k < 4; k++) { if (rule[k] && !got[k]) miss++; if (!rule[k] && got[k]) extra++; }
        }
        Check(miss == 0, "career filters never refuse a row EA's pool rule takes (" + miss + " refused)");
        Check(extra == 0, "career filters take nothing more than the facet part of EA's rule (" + extra + " extra)");
    }

    // a replayed draw sequence; Overrun when DrawN asks for more draws than the path holds
    sealed class PathSource : FarDescCore.IPickSource
    {
        public int[] Path; public int Depth, Limit, Valid, Resident; public bool Overrun; public int Accepted, Loaded;
        public int Rand(int n) { if (Depth >= Limit) { Overrun = true; return 0; } return Path[Depth++]; }
        public bool AcceptResident(int i) { if (Overrun) return false; bool ok = (Valid & (1 << i)) != 0; if (ok) Accepted |= 1 << i; return ok; }
        public bool AcceptFar(ulong id) { if (Overrun) return false; int i = Resident + (int)id - 1; Loaded |= 1 << i; bool ok = (Valid & (1 << i)) != 0; if (ok) Accepted |= 1 << i; return ok; }
    }

    static void DrawExplore(int resident, List<ulong> far, int valid, int need, int[] path, int depth, double p, Dictionary<int, double> prob, ref bool loadsOk)
    {
        int total = resident + far.Count, n = total - depth;
        if (n <= 0) return;
        for (int c = 0; c < n; c++)
        {
            path[depth] = c;
            PathSource s = new PathSource { Path = path, Limit = depth + 1, Valid = valid, Resident = resident };
            int left = FarDescRulesCareer.DrawN(resident, far, s, need, new int[total]);
            if (s.Overrun) { DrawExplore(resident, far, valid, need, path, depth + 1, p / n, prob, ref loadsOk); continue; }
            double v; prob.TryGetValue(s.Accepted, out v); prob[s.Accepted] = v + p / n;
            if (left != Math.Max(0, need - Bits(s.Accepted))) loadsOk = false;
        }
    }

    static int Bits(int m) { int c = 0; while (m != 0) { c += m & 1; m >>= 1; } return c; }

    // EA's loop over the joined pool in a uniform order: the first `need` valid ones in that order
    static void VanillaOrders(int[] perm, int k, int valid, int need, double p, Dictionary<int, double> prob)
    {
        int n = perm.Length;
        if (k == n)
        {
            int acc = 0, got = 0;
            for (int i = 0; i < n && got < need; i++) if ((valid & (1 << perm[i])) != 0) { acc |= 1 << perm[i]; got++; }
            double v; prob.TryGetValue(acc, out v); prob[acc] = v + p;
            return;
        }
        for (int i = k; i < n; i++)
        {
            int t = perm[k]; perm[k] = perm[i]; perm[i] = t;
            VanillaOrders(perm, k + 1, valid, need, p / (n - k), prob);
            t = perm[k]; perm[k] = perm[i]; perm[i] = t;
        }
    }

    static void CareerDrawN()
    {
        int pools = 0; double worst = 0; bool loadsOk = true;
        for (int total = 1; total <= 5; total++)
            for (int resident = 0; resident <= total; resident++)
                for (int need = 1; need <= 3; need++)
                    for (int valid = 0; valid < 1 << total; valid++)
                    {
                        List<ulong> far = new List<ulong>();
                        for (int i = 1; i <= total - resident; i++) far.Add((ulong)i);
                        Dictionary<int, double> got = new Dictionary<int, double>(), want = new Dictionary<int, double>();
                        DrawExplore(resident, far, valid, need, new int[total + 1], 0, 1.0, got, ref loadsOk);
                        int[] perm = new int[total]; for (int i = 0; i < total; i++) perm[i] = i;
                        VanillaOrders(perm, 0, valid, need, 1.0, want);
                        foreach (KeyValuePair<int, double> kv in want) { double g; got.TryGetValue(kv.Key, out g); worst = Math.Max(worst, Math.Abs(g - kv.Value)); }
                        foreach (KeyValuePair<int, double> kv in got) if (!want.ContainsKey(kv.Key)) worst = Math.Max(worst, kv.Value);
                        pools++;
                    }
        Check(worst < 1e-12, "DrawN: the accepted set has EA's distribution over the joined pool on " + pools + " pools (worst error " + worst + ")");
        Check(loadsOk, "DrawN: the need left is need minus the accepted count");
        // far candidates are decided (loaded) only when drawn: with one valid resident and need 1, a pool of 1 resident
        // and 3 far loads at most what was drawn before the resident
        PathSource ps = new PathSource { Path = new int[] { 0 }, Limit = 1, Valid = 1, Resident = 1 };
        FarDescRulesCareer.DrawN(1, new List<ulong> { 1, 2, 3 }, ps, 1, new int[4]);
        Check(!ps.Overrun && ps.Loaded == 0 && ps.Accepted == 1, "DrawN: a first-draw resident accept loads nothing");
    }

    static void InterExplore(int r, int s, string seq, double p, Dictionary<string, double> prob)
    {
        if (r == 0 && s == 0) { double v; prob.TryGetValue(seq, out v); prob[seq] = v + p; return; }
        int n = r + s;
        if (s == 0) { InterExplore(r - 1, s, seq + "R", p, prob); return; }  // NextFrom draws nothing then
        for (int c = 0; c < n; c++)
        {
            int k = FarDescRulesCareer.NextFrom(r, s, delegate(int m) { return m == n ? c : -999; });
            if (k == -999) { prob["bad"] = 1; return; }
            if (k >= 0) InterExplore(r, s - 1, seq + "S", p / n, prob); else InterExplore(r - 1, s, seq + "R", p / n, prob);
        }
    }

    static void CareerInterleave()
    {
        double worst = 0; bool shape = true;
        for (int r = 0; r <= 4; r++)
            for (int s = 0; s <= 4; s++)
            {
                Dictionary<string, double> prob = new Dictionary<string, double>();
                InterExplore(r, s, "", 1.0, prob);
                if (prob.ContainsKey("bad")) { shape = false; continue; }
                double c = 1; for (int i = 1; i <= s; i++) c = c * (r + i) / i;  // C(r+s, s)
                if (prob.Count != (int)Math.Round(c)) shape = false;
                foreach (double v in prob.Values) worst = Math.Max(worst, Math.Abs(v - 1 / c));
            }
        Check(shape && worst < 1e-12, "NextFrom: every interleave of stored into the walked list equally likely (worst error " + worst + ")");
        int draws = 0;
        FarDescRulesCareer.NextFrom(5, 0, delegate(int m) { draws++; return 0; });
        Check(draws == 0, "NextFrom: no draw while nothing is stored");
    }

    // the wrappers' draw-method stage: only the named call of the site call on top, on the same object; nested calls stack
    static void CareerStage()
    {
        object x = new object(), y = new object();
        FarDescRulesCareer.Call c = new FarDescRulesCareer.Call { Self = x };
        bool s0 = FarDescRulesCareer.Stage(c, x, 1) == null, s1 = FarDescRulesCareer.Stage(c, x, 1) == c, s2 = FarDescRulesCareer.Stage(c, x, 1) == null;
        Check(s0 && s1 && s2, "Stage: only the second draw-method call of a site call takes the stored path");
        FarDescRulesCareer.Call n = new FarDescRulesCareer.Call { Self = y, Prev = c };
        Check(FarDescRulesCareer.Stage(n, x, 3) == null && c.N == 3 && FarDescRulesCareer.Stage(n, y, 0) == n, "Stage: a nested site call on another object neither matches nor counts for the outer one");
        Check(FarDescRulesCareer.Stage(null, x, 0) == null, "Stage: no site call, EA's draw method");
    }


    // professor refresh: vacant degrees up front; per degree the first tier that yields wins, a stop ends the search
    static void CareerProfessors()
    {
        List<int> v = FarDescRulesCareer.Vacant(1, 6, delegate(int d) { return d == 2 || d == 5; });
        Check(v.Count == 4 && v[0] == 1 && v[1] == 3 && v[2] == 4 && v[3] == 6, "professors: vacant degrees in degree order, held ones skipped");
        List<int> asked = new List<int>();
        object r = FarDescRulesCareer.FirstTier(3, delegate(int t, out bool stop) { asked.Add(t); stop = false; return t == 1 ? "free adult" : null; });
        Check((string)r == "free adult" && asked.Count == 2, "professors: tier 1 wins after tier 0 is empty, tier 2 (new household) never asked");
        asked.Clear();
        r = FarDescRulesCareer.FirstTier(3, delegate(int t, out bool stop) { asked.Add(t); stop = t == 1; return null; });
        Check(r == null && asked.Count == 2, "professors: a lost load at tier 1 stops before the created household");
        asked.Clear();
        r = FarDescRulesCareer.FirstTier(3, delegate(int t, out bool stop) { asked.Add(t); stop = false; return t == 2 ? "made" : null; });
        Check((string)r == "made" && asked.Count == 3, "professors: created household only when tiers 0 and 1 are empty");
    }
}
