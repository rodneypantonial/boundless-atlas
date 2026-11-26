// Pure parts of seed-only far Sims, phase P1 (sims-3-modernization docs/361 §1.2, §1.4, §6.1): the mix, the generator
// G(world seed, lot, sim time) of generator version pg 1 with its own frozen tables, the population hash, the sidecar
// file (seed + time, nothing per Sim) and the load-time decisions. No game types, so tools/selftest/seedsims checks it
// offline, golden vectors included.
//
// Rules this file holds by construction:
// - Integer arithmetic only, no float, no RandomUtil / RandomGen / System.Random: the same inputs give the same spec,
//   bit for bit, on any machine and edition.
// - pg 1 tables are frozen. A changed table or draw is a new pg with its own code path; a world keeps the pg its
//   sidecar names, and a pg newer than this build makes the feature stand down for that world (file left as it is).
// - Generated ids have bit 0 set (EA's generator never sets it, docs/361 §2.2). A lot is a slot only when EA holds it
//   empty and it is not the household's; a lot whose generated ids meet an EA id is skipped: a Sim of unknown origin
//   is never regenerated or removed. Nothing here creates or removes anything in the game.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace Atlas
{
    public static class SeedCore
    {
        public const int kPgNewest = 1;           // newest generator version this build can run
        public const int kFileVersion = 1, kFileMin = 1;
        public const long kTicksPerDay = 54000;   // TS3W.exe sim clock [verified, FreezeCore]
        public const int kLooksPool = 512;        // pg 1 looks pool size (docs/361 §3.1; baked in P2)
        public const int kMaxFileBytes = 65536;

        // ---- mix and draws (docs/345 §8.1, §8.2) ----

        public static ulong M(ulong z)
        {
            z += 0x9E3779B97F4A7C15UL;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9UL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBUL;
            return z ^ (z >> 31);
        }

        // integer in 0 .. n-1
        public static int Range(ulong draw, int n) { return (int)(((draw >> 32) * (ulong)(uint)n) >> 32); }

        // docs/361 §1.2: seed = M(M(M(worldSeed) xor lotId) xor pg)
        public static ulong LotSeed(ulong worldSeed, ulong lotId, int pg) { return M(M(M(worldSeed) ^ lotId) ^ (ulong)pg); }

        static ulong Draw(ulong lotSeed, ulong gen, int member, int slot)
        {
            return M(M(M(lotSeed ^ gen) ^ (ulong)member) ^ (ulong)slot);
        }

        // ---- pg 1 tables (own content; EA names are resolved and checked against the installed game in P3) ----

        // life stages in sim days, EA's names; their sum is the lifespan [inferred: EA "normal" lifespan shape]
        public static readonly string[] kStage = { "Baby", "Toddler", "Child", "Teen", "YoungAdult", "Adult", "Elder" };
        static readonly int[] kStageDays = { 2, 7, 7, 14, 21, 21, 18 };
        public const int kLifespanDays = 90, kYoungAdultStart = 30;
        public const long kGenTicks = kLifespanDays * kTicksPerDay;
        static readonly int[] kTraitCount = { 2, 2, 3, 4, 5, 5, 5 };  // traits a Sim shows at each stage (prefix of 5 draws)

        // trait names as EA's TraitNames enum spells them [inferred, P3 checks each and its age gate]
        public static readonly string[] kTraits = {
            "Neat", "Slob", "Athletic", "CouchPotato", "Artistic", "Bookworm", "Brave", "Coward",
            "Clumsy", "Friendly", "MeanSpirited", "Genius", "Good", "Evil", "Insane", "Loner",
            "PartyAnimal", "Lucky", "Unlucky", "Neurotic", "Vegetarian", "Virtuoso", "Excitable", "AbsentMinded",
            "Angler", "Charismatic", "Childish", "ComputerWhiz", "Technophobe", "LovesTheOutdoors", "Frugal", "Kleptomaniac" };
        static readonly int[] kTraitConflicts = { 0, 1, 2, 3, 6, 7, 9, 10, 12, 13, 15, 16, 17, 18, 27, 28 };  // pairs

        // careers by EA's OccupationNames [inferred, P3 checks]; weight of index 0 (none) is the unemployed share
        public static readonly string[] kCareers = { "None", "Business", "Criminal", "Culinary", "Journalism", "LawEnforcement",
            "Medical", "Military", "Music", "Political", "Science", "ProfessionalSports" };
        static readonly int[] kCareerWeights = { 20, 10, 6, 9, 7, 7, 8, 6, 7, 6, 8, 6 };
        public const int kCareerTop = 10;

        // names are ours (common given names and surnames), indexes into these lists are what the spec holds
        public static readonly string[] kFirstMale = {
            "Adam", "Ben", "Carl", "Daniel", "Eli", "Frank", "George", "Henry", "Ivan", "Jack", "Kevin", "Leo", "Martin",
            "Nathan", "Oscar", "Paul", "Quentin", "Ray", "Sam", "Tom", "Victor", "Walter", "Xavier", "Yusuf", "Zack",
            "Aaron", "Bruno", "Colin", "Dean", "Ethan", "Felix", "Gavin" };
        public static readonly string[] kFirstFemale = {
            "Alice", "Beth", "Clara", "Diana", "Emma", "Fiona", "Grace", "Hannah", "Iris", "Julia", "Kate", "Laura", "Maya",
            "Nora", "Olivia", "Paula", "Quinn", "Rosa", "Sara", "Tina", "Uma", "Vera", "Wendy", "Ximena", "Yara", "Zoe",
            "Amber", "Bella", "Cora", "Daisy", "Elena", "Flora" };
        public static readonly string[] kLast = {
            "Abbott", "Barnes", "Carver", "Dalton", "Ellis", "Fisher", "Garner", "Hale", "Ingram", "Jensen", "Keller",
            "Lowell", "Mercer", "Norris", "Osborne", "Prescott", "Quill", "Rhodes", "Sutton", "Tanner", "Underwood",
            "Vance", "Whitaker", "York", "Ashby", "Brennan", "Crowley", "Dunmore", "Everly", "Fairbanks", "Goodwin", "Holloway" };

        // draw slots (a new slot or a changed meaning is a new pg)
        const int kSlotOffset = 1, kSlotKind = 2, kSlotAge = 3, kSlotGender = 4, kSlotFirst = 5, kSlotLast = 6, kSlotLooks = 7,
            kSlotCareer = 8, kSlotPace = 9, kSlotFunds = 10, kSlotKids = 11, kSlotElder = 12, kSlotId = 13, kSlotTrait = 0x100;
        const ulong kGenAll = 0xFFFFFFFFUL;  // lot-wide draws that do not depend on the generation

        // ---- the spec ----

        public const int kRelHead = 0, kRelSpouse = 1, kRelChild = 2, kRelParent = 3;
        public static readonly string[] kRel = { "Head", "Spouse", "Child", "Parent" };

        public sealed class Member
        {
            public int Slot, Rel, Gender, Stage, AgeDays, First, Looks, Career, Level;  // Gender 0 male, 1 female
            public ulong Id;
            public int[] Traits;
        }

        public sealed class Household
        {
            public ulong LotId, Gen;
            public int Pg, Last, Funds;
            public long GenStart;
            public List<Member> Members = new List<Member>();  // living at t, by slot

            // canonical text: the bytes the population hash and the golden vectors are taken over
            public string ToLine()
            {
                StringBuilder b = new StringBuilder();
                b.Append("lot=").Append(N(LotId)).Append(" pg=").Append(N(Pg)).Append(" gen=").Append(N(Gen)).Append(" start=").Append(N(GenStart))
                 .Append(" last=").Append(N(Last)).Append(" funds=").Append(N(Funds));
                foreach (Member m in Members)
                {
                    b.Append(" [").Append(N(m.Slot)).Append(' ').Append(kRel[m.Rel]).Append(' ').Append(N(m.Id)).Append(' ').Append(m.Gender == 0 ? 'M' : 'F')
                     .Append(' ').Append(kStage[m.Stage]).Append(' ').Append(N(m.AgeDays)).Append("d first=").Append(N(m.First)).Append(" looks=").Append(N(m.Looks))
                     .Append(" traits=");
                    for (int i = 0; i < m.Traits.Length; i++) b.Append(i == 0 ? "" : ",").Append(N(m.Traits[i]));
                    b.Append(" career=").Append(kCareers[m.Career]).Append(':').Append(N(m.Level)).Append(']');
                }
                return b.ToString();
            }
        }

        static int StageOf(int ageDays)
        {
            int edge = 0;
            for (int s = 0; s < kStageDays.Length; s++) { edge += kStageDays[s]; if (ageDays < edge) return s; }
            return -1;  // past the lifespan: gone
        }

        static int Weighted(ulong draw, int[] weights)
        {
            int total = 0; foreach (int w in weights) total += w;
            int r = Range(draw, total);
            for (int i = 0; i < weights.Length; i++) { if (r < weights[i]) return i; r -= weights[i]; }
            return 0;
        }

        static bool Conflicts(int a, int b)
        {
            if (a == b) return true;
            for (int i = 0; i < kTraitConflicts.Length; i += 2)
                if ((kTraitConflicts[i] == a && kTraitConflicts[i + 1] == b) || (kTraitConflicts[i] == b && kTraitConflicts[i + 1] == a)) return true;
            return false;
        }

        // five distinct, conflict-free traits; a Sim shows the first kTraitCount[stage] of them, so traits stay as it ages
        static int[] DrawTraits(ulong lotSeed, ulong gen, int slot)
        {
            int[] t = new int[5];
            for (int i = 0; i < 5; i++)
            {
                int pick = Range(Draw(lotSeed, gen, slot, kSlotTrait + i), kTraits.Length);
                for (int k = 0; k < kTraits.Length; k++, pick = (pick + 1) % kTraits.Length)
                {
                    bool ok = true;
                    for (int j = 0; j < i && ok; j++) if (Conflicts(t[j], pick)) ok = false;
                    if (ok) break;
                }
                t[i] = pick;  // 32 traits, at most 4 taken and 4 conflicts: a free one always exists
            }
            return t;
        }

        // G(worldSeed, lot, t) for pg. Members gone at t (past the lifespan) are left out; slots keep their numbers.
        // Closed form in t: gen = floor((t + offset(lot)) / lifespan), ages step with whole days since the gen start.
        public static Household Generate(ulong worldSeed, ulong lotId, long t, int pg)
        {
            if (pg != 1) throw new ArgumentException("pg " + pg + " not built");
            if (t < 0) t = 0;
            ulong ls = LotSeed(worldSeed, lotId, pg);
            long offset = Range(Draw(ls, kGenAll, 0, kSlotOffset), (int)kGenTicks);
            ulong gen = (ulong)((t + offset) / kGenTicks);
            Household h = new Household();
            h.LotId = lotId; h.Pg = pg; h.Gen = gen; h.GenStart = (long)gen * kGenTicks - offset;
            int days = (int)((t - h.GenStart) / kTicksPerDay);
            h.Last = Range(Draw(ls, gen, 0, kSlotLast), kLast.Length);
            h.Funds = 1000 + 500 * Range(Draw(ls, gen, 0, kSlotFunds), 37);

            // composition: 0-24 single, 25-59 couple, 60-89 couple with children, 90-99 single parent
            int kind = Range(Draw(ls, gen, 0, kSlotKind), 100);
            bool spouse = kind >= 25 && kind < 90, kids = kind >= 60;
            int headAge = kYoungAdultStart + Range(Draw(ls, gen, 0, kSlotAge), 35);
            int headGender = Range(Draw(ls, gen, 0, kSlotGender), 2);
            List<int[]> plan = new List<int[]>();  // {slot, rel, start age, gender}
            plan.Add(new int[] { 0, kRelHead, headAge, headGender });
            if (spouse)
            {
                int a = Math.Max(kYoungAdultStart, headAge - 3 + Range(Draw(ls, gen, 1, kSlotAge), 7));
                int g = Range(Draw(ls, gen, 1, kSlotGender), 10) == 0 ? headGender : 1 - headGender;
                plan.Add(new int[] { 1, kRelSpouse, a, g });
            }
            if (kids)
            {
                int n = 1 + Range(Draw(ls, gen, 0, kSlotKids), 3), maxAge = Math.Min(29, headAge - kYoungAdultStart);
                for (int i = 0; i < n; i++)
                    plan.Add(new int[] { 2 + i, kRelChild, Range(Draw(ls, gen, 2 + i, kSlotAge), maxAge + 1), Range(Draw(ls, gen, 2 + i, kSlotGender), 2) });
            }
            if (Range(Draw(ls, gen, 0, kSlotElder), 100) < 15)
                plan.Add(new int[] { 5, kRelParent, Math.Min(85, headAge + 20 + Range(Draw(ls, gen, 5, kSlotAge), 10)), Range(Draw(ls, gen, 5, kSlotGender), 2) });

            List<ulong> ids = new List<ulong>();
            foreach (int[] p in plan)
            {
                int slot = p[0];
                // ids are drawn for every planned member, living or not, so a death never shifts another member's id
                ulong id = Draw(ls, gen, slot, kSlotId) | 1UL;
                for (int r = 1; ids.Contains(id); r++) id = M(id ^ (ulong)r) | 1UL;
                ids.Add(id);
                int age = p[2] + days, stage = StageOf(age);
                if (stage < 0) continue;
                Member m = new Member();
                m.Slot = slot; m.Rel = p[1]; m.Id = id; m.Gender = p[3]; m.AgeDays = age; m.Stage = stage;
                m.First = Range(Draw(ls, gen, slot, kSlotFirst), m.Gender == 0 ? kFirstMale.Length : kFirstFemale.Length);
                m.Looks = Range(Draw(ls, gen, slot, kSlotLooks), kLooksPool);
                int[] all = DrawTraits(ls, gen, slot);
                m.Traits = new int[kTraitCount[stage]];
                Array.Copy(all, m.Traits, m.Traits.Length);
                // career: young adult and adult only; level steps every 3-8 days in it, from the young adult start; elders retired
                int career = Weighted(Draw(ls, gen, slot, kSlotCareer), kCareerWeights);
                if (career != 0 && (kStage[stage] == "YoungAdult" || kStage[stage] == "Adult"))
                {
                    int pace = 3 + Range(Draw(ls, gen, slot, kSlotPace), 6);
                    m.Career = career; m.Level = Math.Min(kCareerTop, 1 + (age - kYoungAdultStart) / pace);
                }
                h.Members.Add(m);
            }
            return h;
        }

        // all ids G plans for this lot's household at t, living or not (the collision test uses every one of them)
        public static List<ulong> PlannedIds(ulong worldSeed, ulong lotId, long t, int pg)
        {
            Household h = Generate(worldSeed, lotId, t, pg);
            List<ulong> ids = new List<ulong>();
            ulong ls = LotSeed(worldSeed, lotId, pg);
            for (int slot = 0; slot < 6; slot++)
            {
                ulong id = Draw(ls, h.Gen, slot, kSlotId) | 1UL;
                ids.Add(id);
            }
            foreach (Member m in h.Members) if (!ids.Contains(m.Id)) ids.Add(m.Id);  // re-drawn ids after an in-household clash
            return ids;
        }

        // ---- hashing ----

        public static ulong Fnv(string s, ulong h)
        {
            for (int i = 0; i < s.Length; i++) { h ^= (byte)s[i]; h *= 0x100000001B3UL; h ^= (byte)(s[i] >> 8); h *= 0x100000001B3UL; }
            return h;
        }
        public const ulong kFnvBasis = 0xCBF29CE484222325UL;

        static readonly uint[] sCrc = MakeCrc();
        static uint[] MakeCrc()
        {
            uint[] t = new uint[256];
            for (uint n = 0; n < 256; n++) { uint c = n; for (int k = 0; k < 8; k++) c = (c & 1) != 0 ? 0xEDB88320U ^ (c >> 1) : c >> 1; t[n] = c; }
            return t;
        }
        public static uint Crc32(string ascii)
        {
            uint c = 0xFFFFFFFFU;
            for (int i = 0; i < ascii.Length; i++) c = sCrc[(c ^ (byte)ascii[i]) & 0xFF] ^ (c >> 8);
            return c ^ 0xFFFFFFFFU;
        }

        public static string Hex16(ulong v) { return v.ToString("x16", CultureInfo.InvariantCulture); }
        // every number in the spec line and the sidecar: invariant, whatever the player's locale
        public static string N(long v) { return v.ToString(CultureInfo.InvariantCulture); }
        public static string N(ulong v) { return v.ToString(CultureInfo.InvariantCulture); }

        // ---- load-time decision per lot (the repair rules of P1) ----

        public const int kGen = 0, kSkipNotResidential = 1, kSkipHousehold = 2, kSkipEa = 3, kSkipCollide = 4;
        public static readonly string[] kSlotName = { "gen", "notResidential", "household", "ea", "collide" };

        // householdLot: home or property of the active household, or the active household unknown (unknown = household).
        // eaHousehold: EA holds a household on the lot (promoted, EA's own or moved in while the mod was absent).
        // idCollides: an EA Sim (description or mini record) carries one of the ids G plans here: unknown origin, left alone.
        public static int SlotAction(bool residential, bool householdLot, bool eaHousehold, bool idCollides)
        {
            if (householdLot) return kSkipHousehold;
            if (!residential) return kSkipNotResidential;
            if (eaHousehold) return kSkipEa;
            if (idCollides) return kSkipCollide;
            return kGen;
        }

        // ---- the sidecar: <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\<save key>.seed.jsonl ----
        // A subset of the docs/343 layout: header, one W block per world (seed, pg, stamp ticks + description count, the
        // population hash for the regenerate check), Z with line count and CRC-32. Nothing per Sim, nothing per lot.

        public sealed class World
        {
            public string Name;
            public long Ticks;
            public int Sims, Pg, Lots;
            public ulong Seed, Hash;
        }

        public static string Format(string writer, string key, List<World> worlds)
        {
            List<World> w = new List<World>(worlds);
            w.Sort(delegate(World p, World q) { return string.CompareOrdinal(p.Name, q.Name); });
            StringBuilder b = new StringBuilder();
            b.Append("{\"atlasSeed\":").Append(N(kFileVersion)).Append(",\"min\":").Append(N(kFileMin)).Append(",\"writer\":\"").Append(Clean(writer))
             .Append("\",\"key\":\"").Append(Clean(key)).Append("\",\"worlds\":").Append(N(w.Count)).Append("}\n");
            foreach (World x in w)
                b.Append("{\"t\":\"W\",\"w\":\"").Append(Clean(x.Name)).Append("\",\"ticks\":\"").Append(N(x.Ticks)).Append("\",\"sims\":").Append(N(x.Sims))
                 .Append(",\"seed\":\"").Append(Hex16(x.Seed)).Append("\",\"mv\":{\"pg\":").Append(N(x.Pg)).Append("},\"h\":\"").Append(Hex16(x.Hash))
                 .Append("\",\"lots\":").Append(N(x.Lots)).Append(",\"n\":0}\n");
            string body = b.ToString();
            return body + "{\"t\":\"Z\",\"lines\":" + N(1 + w.Count) + ",\"crc\":\"" + Crc32(body).ToString("x8", CultureInfo.InvariantCulture) + "\"}\n";
        }

        // printable ASCII without quote or backslash; anything else becomes '_'
        public static string Clean(string s)
        {
            if (s == null) return "";
            char[] c = s.ToCharArray();
            for (int i = 0; i < c.Length; i++) if (c[i] < 0x20 || c[i] > 0x7E || c[i] == '"' || c[i] == '\\') c[i] = '_';
            return new string(c);
        }

        // raw value of "key": in one flat line (string without quotes, number, or {...}); null when absent
        static string Field(string line, string key)
        {
            string k = "\"" + key + "\":";
            int i = line.IndexOf(k, StringComparison.Ordinal);
            if (i < 0) return null;
            i += k.Length;
            if (i >= line.Length) return null;
            if (line[i] == '"') { int e = line.IndexOf('"', i + 1); return e < 0 ? null : line.Substring(i + 1, e - i - 1); }
            if (line[i] == '{') { int e = line.IndexOf('}', i); return e < 0 ? null : line.Substring(i, e - i + 1); }
            int j = i; while (j < line.Length && (char.IsDigit(line[j]) || line[j] == '-')) j++;
            return j == i ? null : line.Substring(i, j - i);
        }

        static bool Int(string s, out int v) { v = 0; return s != null && int.TryParse(s, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out v); }
        static bool Long(string s, out long v) { v = 0; return s != null && long.TryParse(s, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out v); }
        static bool Hex(string s, out ulong v) { v = 0; return s != null && s.Length == 16 && ulong.TryParse(s, NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out v); }

        // statuses: ok, missing (no file or no block for this world), bad (integrity), version (min above this reader),
        // stale (stamp differs: a travel return, an older save restored, a save made without the mod), pgnew (the world's pg is newer
        // than this build: stand down, leave the file alone)
        public static string Parse(string text, out List<World> worlds)
        {
            worlds = new List<World>();
            if (text == null) return "missing";
            if (text.Length == 0 || text.Length > kMaxFileBytes || text[text.Length - 1] != '\n') return "bad";
            string[] lines = text.Substring(0, text.Length - 1).Split('\n');
            if (lines.Length < 2) return "bad";
            string z = lines[lines.Length - 1];
            int zl; uint crc;
            if (Field(z, "t") != "Z" || !Int(Field(z, "lines"), out zl) || zl != lines.Length - 1) return "bad";
            string body = text.Substring(0, text.Length - z.Length - 1);
            if (!uint.TryParse(Field(z, "crc") ?? "", NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out crc) || crc != Crc32(body)) return "bad";
            int ver, min, count;
            if (!Int(Field(lines[0], "atlasSeed"), out ver) || !Int(Field(lines[0], "min"), out min) || !Int(Field(lines[0], "worlds"), out count)) return "bad";
            if (min > kFileVersion) return "version";
            int i = 1;
            for (int b = 0; b < count; b++)
            {
                if (i >= lines.Length - 1 || Field(lines[i], "t") != "W") return "bad";
                string l = lines[i];
                World w = new World();
                w.Name = Field(l, "w");
                string mv = Field(l, "mv");
                int n, pg;
                if (w.Name == null || !Long(Field(l, "ticks"), out w.Ticks) || !Int(Field(l, "sims"), out w.Sims) || !Hex(Field(l, "seed"), out w.Seed)
                    || mv == null || !Int(Field(mv, "pg"), out pg) || !Int(Field(l, "n"), out n) || n < 0) return "bad";
                w.Pg = pg;
                Hex(Field(l, "h"), out w.Hash);   // optional (diagnosis): 0 when absent
                Int(Field(l, "lots"), out w.Lots);
                i += 1 + n;                         // lines of later versions inside a block are skipped
                worlds.Add(w);
            }
            if (i != lines.Length - 1) return "bad";
            return "ok";
        }

        // The world's state at load. ok: the seed, pg and hash of the file. stale (block of this game and world, stamp
        // differs: a travel return, an older save of the same game, a save made without the mod): the seed and pg are KEPT,
        // only the hash is not comparable (0). The seed is the world's identity, not state: G is memoryless and everything
        // that changed in between is EA state, which the slot rules read at every load (docs/361 §6.6). pgnew: stand
        // down. missing / bad / version: a new seed (newSeed, drawn by the caller from the OS source), newest pg. The
        // .sims3 is never touched.
        public static string Resolve(string text, string world, long ticks, int sims, ulong newSeed, out World state)
        {
            List<World> ws;
            string st = Parse(text, out ws);
            World hit = null;
            if (st == "ok") { foreach (World w in ws) if (w.Name == Clean(world)) hit = w; if (hit == null) st = "missing"; }
            if (hit != null && hit.Pg > kPgNewest) { state = hit; return "pgnew"; }
            if (hit != null && hit.Pg < 1) st = "bad";
            else if (hit != null && (hit.Ticks != ticks || hit.Sims != sims)) st = "stale";
            state = new World();
            state.Name = Clean(world);
            if (st == "ok") { state.Seed = hit.Seed; state.Pg = hit.Pg; state.Hash = hit.Hash; state.Lots = hit.Lots; state.Ticks = hit.Ticks; state.Sims = hit.Sims; }
            else if (st == "stale") { state.Seed = hit.Seed; state.Pg = hit.Pg; }
            else { state.Seed = newSeed; state.Pg = kPgNewest; }
            return st;
        }

        // Blocks to write at a save: this world's new block plus every other world's block of the file as read, so a
        // travel save keeps the home world's seed. A file that did not parse contributes nothing.
        public static List<World> Merge(string oldText, World current)
        {
            List<World> ws, outp = new List<World>();
            if (Parse(oldText, out ws) == "ok") foreach (World w in ws) if (w.Name != current.Name) outp.Add(w);
            outp.Add(current);
            return outp;
        }

        // In-game check that this runtime computes what the offline selftest froze (docs/361 kill criterion 5: any golden
        // difference between editions, machines or runs stops the feature). null = pass, else what differs.
        public static string SelfCheck()
        {
            if (M(0) != 0xe220a8397b1dcdafUL) return "M(0)";
            if (LotSeed(0x9c41d2e07b53a611UL, 7215113988226514UL, 1) != 0x2aebc8589dd9f080UL) return "seed vector";
            string g = Hex16(Fnv(Generate(0x9c41d2e07b53a611UL, 3, 13 * kTicksPerDay + 777, 1).ToLine(), kFnvBasis));
            return g == "1c62f76a468afdc3" ? null : "golden lot 3 (" + g + ")";
        }

        // population hash over the generated lots, in lot id order
        public static ulong PopulationHash(ulong worldSeed, List<ulong> lots, long t, int pg, out int sims)
        {
            List<ulong> l = new List<ulong>(lots);
            l.Sort();
            ulong h = kFnvBasis; sims = 0;
            foreach (ulong lot in l) { Household x = Generate(worldSeed, lot, t, pg); sims += x.Members.Count; h = Fnv(x.ToLine() + "\n", h); }
            return h;
        }
    }
}
