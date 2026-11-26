using System;
using System.Collections.Generic;
using Atlas;

// Offline checks of the Demo class (b) site rules (mods/atlas/src/FarDescRulesDemo.cs, docs/045 §8.2): share delta,
// share rows in the facet section (encode, decode, told apart from Sim rows, through the record frame), sums, field
// apply, stored human and elder counts, the ratios, Secrets' buckets and five draws with EA's odds.
static partial class FarDescTest
{
    static void Demo()
    {
        // delta: after minus before, unchanged left out
        Dictionary<uint, double> a = new Dictionary<uint, double> { { 1, 5 }, { 2, 1.5 }, { 3, 7 } };
        Dictionary<uint, double> b = new Dictionary<uint, double> { { 1, 8 }, { 2, 1.5 }, { 3, 6 }, { 4, 0.25 } };
        Dictionary<uint, double> d = FarDescDemo.Delta(a, b);
        Check(d.Count == 3 && d[1] == 3 && d[3] == -1 && d[4] == 0.25 && !d.ContainsKey(2), "share delta");

        // rows: word 0 = 0, magic, 3 entries per row; decode skips Sim rows and returns the same share
        Dictionary<uint, double> share = new Dictionary<uint, double>();
        for (uint k = 1; k <= 7; k++) share[k * 2654435761u] = k * 0.1f + (k % 2 == 0 ? 1e6 : 0);
        List<ulong> rows = FarDescDemo.EncodeRows(share);
        Check(rows.Count == 3 * 8 && rows[0] == 0 && FarDescDemo.IsShareRow(rows, 0) && FarDescDemo.IsShareRow(rows, 2), "share rows: 7 entries in 3 rows");
        List<ulong> section = new List<ulong>();
        FarDescCore.Facets sim = new FarDescCore.Facets(); sim.Id = 0x77; sim.AgeGenderSpecies = 0x120;
        ulong[] row = new ulong[8]; FarDescCore.Pack(sim, row, 0); section.AddRange(row); section.AddRange(rows);
        Dictionary<uint, double> back = FarDescDemo.DecodeRows(section);
        bool same = back != null && back.Count == share.Count;
        if (same) foreach (KeyValuePair<uint, double> kv in share) same &= back.ContainsKey(kv.Key) && back[kv.Key] == kv.Value;
        Check(same, "share rows decode to the same share, Sim rows skipped");
        Check(FarDescDemo.DecodeRows(new List<ulong>(row)).Count == 0, "Sim rows only: empty share");
        List<ulong> broken = new List<ulong>(rows); broken[1] = 5;
        Check(FarDescDemo.DecodeRows(broken) == null, "a share row without the magic is refused");
        broken = new List<ulong>(rows); broken[1] = (ulong)FarDescDemo.kShareMagic << 32 | 4;
        Check(FarDescDemo.DecodeRows(broken) == null, "a share row with too many entries is refused");
        List<ulong> er = FarDescDemo.EncodeRows(new Dictionary<uint, double>());
        Check(er.Count == 8 && FarDescDemo.HasShareRow(er) && FarDescDemo.DecodeRows(er).Count == 0, "empty share: one marker row, decodes empty");
        Check(!FarDescDemo.HasShareRow(new List<ulong>(row)), "Sim rows only: no share row (an older record)");

        // through the record frame: the facet section keeps 64-byte rows (the native FacetLoad needs len % 64 == 0)
        FarDescCore.Record r = new FarDescCore.Record(); r.GroupId = 9; r.Add(FarDescCore.kSecFacets, FarDescCore.U64s(section));
        byte[] bytes = FarDescCore.Encode(r); int why;
        FarDescCore.Record rr = FarDescCore.Decode(bytes, bytes.Length, out why);
        byte[] fs = rr != null ? rr.First(FarDescCore.kSecFacets) : null;
        ulong[] words = fs != null ? FarDescCore.ToU64s(fs) : null;
        Check(fs != null && fs.Length % 64 == 0 && words[0] == 0x77 && FarDescDemo.DecodeRows(words).Count == share.Count, "share rows through the record frame");

        // sums over groups, field apply in the field's type
        Dictionary<uint, double> t = FarDescDemo.Sum(new Dictionary<uint, double>[] { a, b, d });
        Check(t[1] == 16 && t[2] == 3 && t[3] == 12 && t[4] == 0.5, "share sum");
        Check((uint)FarDescDemo.Apply(5u, 3) == 8u && (int)FarDescDemo.Apply(-2, 3) == 1 && (float)FarDescDemo.Apply(1.5f, 0.25) == 1.75f, "apply uint / int / float");
        Check((uint)FarDescDemo.Apply(2u, -3) == uint.MaxValue, "uint wraps as EA's -- would");
        Check(FarDescDemo.Apply("x", 1) == null && !FarDescDemo.Numeric(typeof(string)) && FarDescDemo.Numeric(typeof(uint)), "only numeric fields are shared");
        Check(FarDescDemo.KeyOf("A", "B", "m", -1) != FarDescDemo.KeyOf("A", "B", "m", 0) && FarDescDemo.KeyOf("A", "B", "m", 0) != FarDescDemo.KeyOf("A", "B", "m", 1)
            && FarDescDemo.KeyOf("A", "B", "m", 0) != FarDescDemo.KeyOf("C", "B", "m", 0), "share keys differ by class, field and index");
        // integer shares stay exact through the double sum (counts up to 2^53)
        Dictionary<uint, double>[] many = new Dictionary<uint, double>[1000];
        for (int i = 0; i < many.Length; i++) many[i] = new Dictionary<uint, double> { { 1, 3 } };
        Check(FarDescDemo.Sum(many)[1] == 3000 && (uint)FarDescDemo.Apply(7u, FarDescDemo.Sum(many)[1]) == 3007u, "integer share sum exact");

        // stored humans and elders (IsHuman: species Human or none; Elder exactly)
        uint[] ags = { 0x140, 0x120, 0x040, 0x0420, 0x0840, 0x108, 0x140 };  // elder human, adult, elder none-species, cat, dog elder, teen, elder
        FarDescDemo.Counts c = FarDescDemo.Count(ags);
        Check(c.Humans == 5 && c.Elders == 3, "stored humans 5, elders 3: " + c.Humans + "/" + c.Elders);
        Check(Math.Abs(FarDescDemo.Ratio(3, 7, 3) - 0.3) < 1e-7 && FarDescDemo.Ratio(4, 0, 0) == 0f, "occult ratio over resident + stored humans, 0 without humans");
        Check(Math.Abs(FarDescDemo.ElderDensity(2, 1, 8, 2) - 0.3) < 1e-7 && float.IsNaN(FarDescDemo.ElderDensity(0, 0, 0, 0)), "elder density (NaN at 0 / 0 as EA)");
        // the ratio with the store equals EA's ratio over the joined population
        float joined = (float)5 / (float)50;  // EA's expression over the joined list (x87: compared rounded to float)
        Check((float)FarDescDemo.Ratio(5, 40, 10) == (float)joined, "ratio equals EA's over the joined list");

        // Secrets buckets and draws
        Check(FarDescDemo.SecretsBucket(0x104) == 0 && FarDescDemo.SecretsBucket(0x108) == 1 && FarDescDemo.SecretsBucket(0x110) == 2 && FarDescDemo.SecretsBucket(0x140) == 2
            && FarDescDemo.SecretsBucket(0x102) == -1 && FarDescDemo.SecretsBucket(0x101) == -1, "Secrets age buckets");
        int calls = 0;
        Check(FarDescDemo.DrawIndex(1, delegate(int lo, int hi) { calls++; return 0; }) == 0 && calls == 0, "one candidate: no draw (EA's list draw)");
        Check(FarDescDemo.DrawIndex(5, delegate(int lo, int hi) { calls++; return hi; }) == 4 && calls == 1, "n candidates: GetInt(0, n - 1)");
        SecretsOdds();
    }

    // Exact odds of Secrets' five draws over a joined (resident + stored) pool: enumerate every draw path and compare the
    // probability of each 5-tuple with EA's walk over the same Sims in another list order (residents and stored mixed).
    static void SecretsOdds()
    {
        ulong[] children = { 1, 2 }, teens = { 3 }, others = { 4, 5, 6 };
        List<ulong> allA = new List<ulong>(), allB = new List<ulong>();
        allA.AddRange(children); allA.AddRange(teens); allA.AddRange(others);  // our order: residents then stored
        allB.AddRange(new ulong[] { 6, 3, 1, 5, 2, 4 });                       // another order of the same Sims (vanilla's walk)
        Dictionary<string, double> pa = SecretsDist(new List<ulong>(children), new List<ulong>(teens), new List<ulong>(others), allA);
        Dictionary<string, double> pb = SecretsDist(new List<ulong>(new ulong[] { 2, 1 }), new List<ulong>(teens), new List<ulong>(new ulong[] { 6, 5, 4 }), allB);
        bool same = pa.Count == pb.Count;
        double sum = 0;
        foreach (KeyValuePair<string, double> kv in pa) { double v; same &= pb.TryGetValue(kv.Key, out v) && Math.Abs(v - kv.Value) < 1e-12; sum += kv.Value; }
        Check(same && Math.Abs(sum - 1) < 1e-12, "Secrets: same odds for every 5-tuple whatever the list order (" + pa.Count + " tuples)");
        Check(!FarDescDemo.SecretsPick(new List<ulong>(), new List<ulong>(teens), new List<ulong>(others), allA, delegate(int lo, int hi) { return lo; }, new ulong[5]), "Secrets: no child, no text");
        Check(!FarDescDemo.SecretsPick(new List<ulong> { 1 }, new List<ulong> { 3 }, new List<ulong> { 4 }, new List<ulong> { 1, 3, 4 }, delegate(int lo, int hi) { return lo; }, new ulong[5]), "Secrets: nobody left for the fifth draw, no text");
    }

    // probability of each outcome tuple, enumerating every value the draws can take (each GetInt uniform)
    static Dictionary<string, double> SecretsDist(List<ulong> child, List<ulong> teen, List<ulong> other, List<ulong> all)
    {
        Dictionary<string, double> p = new Dictionary<string, double>();
        Walk(child, teen, other, all, new List<int>(), 1.0, p);
        return p;
    }

    static void Walk(List<ulong> child, List<ulong> teen, List<ulong> other, List<ulong> all, List<int> script, double prob, Dictionary<string, double> p)
    {
        // replay the script; at the first draw beyond it, branch over every value
        int at = 0, branchN = -1;
        ulong[] picks = new ulong[5];
        bool ok = FarDescDemo.SecretsPick(child, teen, other, all, delegate(int lo, int hi)
        {
            if (at < script.Count) return script[at++];
            if (branchN < 0) branchN = hi - lo + 1;
            at++;
            return lo;
        }, picks);
        if (branchN > 0)
        {
            for (int v = 0; v < branchN; v++) { List<int> s = new List<int>(script); s.Add(v); Walk(child, teen, other, all, s, prob / branchN, p); }
            return;
        }
        string key = ok ? string.Join(",", Array.ConvertAll(picks, x => x.ToString())) : "null";
        double old; p.TryGetValue(key, out old); p[key] = old + prob;
    }
}
