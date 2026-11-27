// Pure rules of seed-only far Sims, phases P2-P4 (sims-3-modernization docs/361 §1.3, §2.3, §2.4, §3.1, §6.1, §6.4,
// §6.5; Atlas docs/048): the looks pool keys, index and pick (P2), the evict test and the durable set (P3), the far test
// and the shadow lot pick (P3), the save gate and the relationship audit (P4), the virtual-record lookup (P4). No game
// types, so tools/selftest/seedsims checks it offline next to SeedCore.
//
// Household rule by construction: every decision takes the household, selected and unknown-scope facts first, and each
// of them alone keeps the household EA's (promote / keep). Nothing here creates, removes or changes anything in the game.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace Atlas
{
    public static class SeedRules
    {
        // ---- P2: looks pool (docs/361 §3.1) ----

        // one bucket per life stage and gender; an entry holds up to five outfit categories
        public const int kBuckets = 14;
        public static readonly string[] kCats = { "Everyday", "Formalwear", "Sleepwear", "Swimwear", "Athletic" };
        public const uint kTypeXml = 0x0333406C;  // the index is a text resource of the tuning type (read with LoadXMLString)
        public const int kIndexVersion = 1;
        public const int kMaxPerBucket = 512;

        public static int Bucket(int stage, int gender) { return stage * 2 + gender; }

        // instance of one pool outfit and of the index; the authoring tool (tools/looks-pool.ts) computes the same values
        public static ulong PoolInstance(int pg, int bucket, int index, int cat)
        {
            return SeedCore.Fnv("atlas:looks:pg" + SeedCore.N(pg) + ":b" + SeedCore.N(bucket) + ":" + SeedCore.N(index) + ":" + SeedCore.N(cat), SeedCore.kFnvBasis);
        }
        public static ulong IndexInstance(int pg) { return SeedCore.Fnv("atlas:looks:pg" + SeedCore.N(pg) + ":index", SeedCore.kFnvBasis); }

        public sealed class Pool
        {
            public int Pg;
            public uint Type, Group;          // type and group of every outfit resource in the pool
            public int[] Count = new int[kBuckets];
            public int[] Cats = new int[kBuckets];  // bit c = category kCats[c] present in every entry of the bucket
            public ulong Hash;                // over the index text: logged at load, kept by the creator per pg
        }

        // "atlas-looks 1 pg=1 type=<8 hex> group=<8 hex>" then one line per bucket "b<k> <count> <cat mask>"
        public static string FormatIndex(Pool p)
        {
            StringBuilder b = new StringBuilder();
            b.Append("atlas-looks ").Append(SeedCore.N(kIndexVersion)).Append(" pg=").Append(SeedCore.N(p.Pg)).Append(" type=")
             .Append(p.Type.ToString("x8", CultureInfo.InvariantCulture)).Append(" group=").Append(p.Group.ToString("x8", CultureInfo.InvariantCulture)).Append('\n');
            for (int k = 0; k < kBuckets; k++) b.Append('b').Append(SeedCore.N(k)).Append(' ').Append(SeedCore.N(p.Count[k])).Append(' ').Append(SeedCore.N(p.Cats[k])).Append('\n');
            return b.ToString();
        }

        // null = refused (with why), never a partly read pool
        public static Pool ParseIndex(string text, int pg, out string why)
        {
            why = null;
            if (text == null) { why = "no index"; return null; }
            string[] lines = text.Replace("\r", "").Split('\n');
            string[] head = lines[0].Split(' ');
            if (head.Length != 5 || head[0] != "atlas-looks") { why = "not a looks index"; return null; }
            if (head[1] != SeedCore.N(kIndexVersion)) { why = "index version " + head[1]; return null; }
            Pool p = new Pool();
            if (!Field(head[2], "pg=", out p.Pg) || p.Pg != pg) { why = "pg " + head[2] + " (want " + pg + ")"; return null; }
            if (!HexField(head[3], "type=", out p.Type) || !HexField(head[4], "group=", out p.Group)) { why = "type/group"; return null; }
            int seen = 0;
            for (int i = 1; i < lines.Length; i++)
            {
                if (lines[i].Length == 0) continue;
                string[] f = lines[i].Split(' ');
                int k, n, c;
                if (f.Length != 3 || f[0].Length < 2 || f[0][0] != 'b' || !Int(f[0].Substring(1), out k) || !Int(f[1], out n) || !Int(f[2], out c)
                    || k < 0 || k >= kBuckets || n < 0 || n > kMaxPerBucket || c < 0 || c >= (1 << kCats.Length) || (seen & (1 << k)) != 0)
                { why = "line " + i; return null; }
                seen |= 1 << k; p.Count[k] = n; p.Cats[k] = n == 0 ? 0 : c;
            }
            if (seen != (1 << kBuckets) - 1) { why = "buckets missing"; return null; }
            p.Hash = SeedCore.Fnv(FormatIndex(p), SeedCore.kFnvBasis);
            return p;
        }

        // entry of a member: looks (0 .. kLooksPool-1, drawn by G) folded into the bucket; -1 = the bucket is empty (no
        // create: a Sim is never built with EA's random CAS instead)
        public static int Pick(Pool p, int stage, int gender, int looks)
        {
            int n = p.Count[Bucket(stage, gender)];
            return n <= 0 ? -1 : looks % n;
        }

        static bool Int(string s, out int v) { return int.TryParse(s, NumberStyles.None, CultureInfo.InvariantCulture, out v); }
        static bool Field(string s, string name, out int v) { v = 0; return s.StartsWith(name, StringComparison.Ordinal) && Int(s.Substring(name.Length), out v); }
        static bool HexField(string s, string name, out uint v)
        {
            v = 0;
            return s.StartsWith(name, StringComparison.Ordinal) && s.Length == name.Length + 8
                && uint.TryParse(s.Substring(name.Length), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out v);
        }

        // ---- P3: the durable set (docs/361 §1.3 line 4) ----

        // one canonical line per member, from the spec or from EA's objects (game side builds the same fields):
        // id, first and last name, stage, gender, visible traits (sorted names), career name. The career level is left
        // out: P3 sets the occupation only (G-543).
        public static string MemberLine(ulong id, string first, string last, string stage, bool female, List<string> traits, string career)
        {
            List<string> t = new List<string>(traits);
            t.Sort(StringComparer.Ordinal);
            return SeedCore.N(id) + " " + first + " " + last + " " + stage + " " + (female ? "F" : "M") + " " + string.Join(",", t.ToArray()) + " " + career;
        }

        public static List<string> SpecLines(SeedCore.Household h)
        {
            List<string> r = new List<string>();
            foreach (SeedCore.Member m in h.Members)
            {
                List<string> t = new List<string>();
                foreach (int i in m.Traits) t.Add(SeedCore.kTraits[i]);
                r.Add(MemberLine(m.Id, FirstName(m), SeedCore.kLast[h.Last], SeedCore.kStage[m.Stage], m.Gender == 1, t, SeedCore.kCareers[m.Career]));
            }
            r.Sort(StringComparer.Ordinal);
            return r;
        }

        public static string FirstName(SeedCore.Member m) { return m.Gender == 0 ? SeedCore.kFirstMale[m.First] : SeedCore.kFirstFemale[m.First]; }

        // generated band of family funds [inferred: bills and wages of a far household stay inside it]
        public static bool FundsInBand(int funds, int specFunds) { return funds >= specFunds / 2 && funds <= specFunds * 2; }

        // ---- P3: the evict test (docs/361 §1.3, §6.4 L1-L5, C5, C6) ----

        public sealed class Facts
        {
            public bool Household, Selected, Unknown, EverHousehold;  // any member, either direction
            public int OutsideRelations;   // relationships with a Sim outside the household that is not transient itself
            public int InboundRefs;        // members found in a listed holder (role, academics, L5 statics, situations)
            public bool MiniProtected;     // a mini record of a member carries protection flags (L1)
            public bool Occult, Pregnant;  // never generated
            public int Funds = -1;         // -1 unknown
            public List<string> Observed;  // MemberLine of every EA member, sorted; null = could not be read
        }

        // null = evict (back to virtual), else the reason it is promoted (stays EA's for good)
        public static string Verdict(Facts f, SeedCore.Household spec)
        {
            if (f == null || spec == null) return "unknown";
            if (f.Household || f.EverHousehold) return "household";
            if (f.Selected) return "selected";
            if (f.Unknown) return "unknown";
            if (f.OutsideRelations > 0) return "relation";
            if (f.InboundRefs > 0) return "inbound";
            if (f.MiniProtected) return "mini";
            if (f.Occult) return "occult";
            if (f.Pregnant) return "pregnant";
            if (f.Funds < 0 || !FundsInBand(f.Funds, spec.Funds)) return "funds";
            if (f.Observed == null) return "unread";
            List<string> want = SpecLines(spec);
            if (want.Count != f.Observed.Count) return "members";
            for (int i = 0; i < want.Count; i++) if (want[i] != f.Observed[i]) return "durable";
            return null;
        }

        public static readonly string[] kVerdicts = { "household", "selected", "unknown", "relation", "inbound", "mini", "occult", "pregnant", "funds", "unread", "members", "durable" };

        // ---- P3: far test and the shadow lot ----

        // a transient household is far when every one of its members is farther than band (m) from every household Sim
        // and from the camera. A distance that could not be read (negative) is near: unknown keeps it EA's.
        public static bool IsFar(float nearestHouseholdSim, float camera, float band)
        {
            if (nearestHouseholdSim < 0 || camera < 0) return false;
            return nearestHouseholdSim > band && camera > band;
        }

        // the shadow lot: the slot farthest from the household's home with at least minDist; ties by lot id. -1 none.
        public static int ShadowPick(List<ulong> lots, List<float> dist, float minDist)
        {
            int best = -1;
            for (int i = 0; i < lots.Count; i++)
            {
                if (dist[i] < minDist) continue;
                if (best < 0 || dist[i] > dist[best] || (dist[i] == dist[best] && lots[i] < lots[best])) best = i;
            }
            return best;
        }

        // ---- P4: the save gate and the relationship audit (docs/361 §2.4 N1, N2; §6.5 item 5 C6) ----

        public const uint kAllow = 0, kRefuseCode = 4281420;  // SaveBracket.kRefuseCode (no game types here)

        // normal save: refused (EA's own error dialog) while an evicted household is still listed (C6) or a household Sim
        // stands outside the loaded world (N1). A travel save cannot be refused: allowed, the caller counts.
        public static uint Gate(bool travel, int evictPending, int simOutsideWorld, out string why)
        {
            why = null;
            if (evictPending > 0) why = "evict-pending " + evictPending;
            else if (simOutsideWorld > 0) why = "sim-outside-world " + simOutsideWorld;
            if (why == null || travel) return kAllow;
            return kRefuseCode;
        }

        public const int kRelKeep = 0, kRelPromote = 1, kRelStrip = 2;
        public static readonly string[] kRelAction = { "keep", "promote", "strip" };

        // a relationship whose other side is about to be written: kept when that Sim is in the save; a generated id that
        // is not (virtual, by construction impossible) is promoted when G still owns it on a free slot, else stripped
        public static int RelationAction(bool otherInSave, bool generatedId, bool ownerSlotFree)
        {
            if (otherInSave) return kRelKeep;
            if (generatedId && ownerSlotFree) return kRelPromote;
            return kRelStrip;
        }

        // ---- P4: virtual record without a description ----

        // the slot and member G gives the id at t, or null. Ids with bit 0 clear are EA's (C4): never ours.
        public static SeedCore.Member FindVirtual(ulong worldSeed, List<ulong> slots, long t, int pg, ulong id, out ulong lot)
        {
            lot = 0;
            if ((id & 1UL) == 0) return null;
            foreach (ulong l in slots)
                foreach (SeedCore.Member m in SeedCore.Generate(worldSeed, l, t, pg).Members)
                    if (m.Id == id) { lot = l; return m; }
            return null;
        }
    }
}
