// Pure parts of the demographic class (b) sites of the far description store (docs/045 §8.2, FarDescSitesDemo.cs):
// the group share of EA's story-progression demographics, its rows in the record's facet section, the sum over stored
// groups, the human and age counts of stored Sims from their facet rows, and EA's list draw. No game types: compiled
// into the mod and into the offline self-test (tools/selftest/fardesc).
//
// A share is the change EA's own Add calls make to one demographic's numeric fields for one group (key = 32-bit hash
// of "Concrete/Declaring.field" or "...field[i]", value = after minus before). Collect adds the sum of all shares.
// Near-exact, accepted by Rodney (2026-11-27): EA adds every Sim in list order in one float accumulation; here each
// group's float share is summed apart and added afterwards, so float fields (histogram bucket values, scaled counts) can
// differ from vanilla in the last bits, and the friend histograms' RemoveItem clamp (it refuses a removal from an empty
// bucket) sees a different bucket state than vanilla's single pass. Integer fields (counts) are exact.
using System;
using System.Collections.Generic;

namespace Atlas
{
    public static class FarDescDemo
    {
        // marker in word 1 of a share row (word 0 = 0: never a Sim id, so LoadIndex tells share rows from Sim rows)
        public const uint kShareMagic = 0x4F4D4446;  // "FDMO"
        public const int kEntriesPerRow = 3;

        public static uint KeyOf(string concrete, string declaring, string field, int index)
        {
            return FarDescCore.Key32(concrete + "/" + declaring + "." + field + (index >= 0 ? "[" + index + "]" : ""));
        }

        // after minus before, entries that did not change left out
        public static Dictionary<uint, double> Delta(Dictionary<uint, double> before, Dictionary<uint, double> after)
        {
            Dictionary<uint, double> d = new Dictionary<uint, double>();
            foreach (KeyValuePair<uint, double> kv in after)
            {
                double b; before.TryGetValue(kv.Key, out b);
                if (kv.Value != b) d[kv.Key] = kv.Value - b;
            }
            foreach (KeyValuePair<uint, double> kv in before) if (!after.ContainsKey(kv.Key) && kv.Value != 0) d[kv.Key] = -kv.Value;
            return d;
        }

        // rows of 8 words: w0 = 0, w1 = magic << 32 | entries in this row, then (key, double bits) pairs; keys sorted.
        // An empty share still writes one row with 0 entries: a record without any share row is older than the share
        // rows (FarDesc.LoadIndex loads such groups back).
        public static List<ulong> EncodeRows(Dictionary<uint, double> share)
        {
            List<uint> keys = new List<uint>(share.Keys);
            keys.Sort();
            List<ulong> w = new List<ulong>();
            for (int i = 0; i < keys.Count || (i == 0 && keys.Count == 0); i += kEntriesPerRow)
            {
                int n = Math.Min(kEntriesPerRow, keys.Count - i);
                w.Add(0); w.Add((ulong)kShareMagic << 32 | (uint)n);
                for (int e = 0; e < kEntriesPerRow; e++)
                {
                    if (e < n) { w.Add(keys[i + e]); w.Add((ulong)BitConverter.DoubleToInt64Bits(share[keys[i + e]])); }
                    else { w.Add(0); w.Add(0); }
                }
            }
            return w;
        }

        // true when the words hold at least one share row (records of this build always do)
        public static bool HasShareRow(IList<ulong> words) { for (int r = 0; r * 8 + 7 < words.Count; r++) if (IsShareRow(words, r)) return true; return false; }

        public static bool IsShareRow(IList<ulong> words, int row) { return words[row * 8] == 0 && (uint)(words[row * 8 + 1] >> 32) == kShareMagic; }

        // the share from its rows (rows whose word 0 is not 0 are skipped: Sim rows); null when a share row is malformed
        public static Dictionary<uint, double> DecodeRows(IList<ulong> words)
        {
            Dictionary<uint, double> d = new Dictionary<uint, double>();
            for (int r = 0; r * 8 + 7 < words.Count; r++)
            {
                if (words[r * 8] != 0) continue;
                if (!IsShareRow(words, r)) return null;
                int n = (int)(uint)words[r * 8 + 1];
                if (n < 0 || n > kEntriesPerRow) return null;
                for (int e = 0; e < n; e++) d[(uint)words[r * 8 + 2 + e * 2]] = BitConverter.Int64BitsToDouble((long)words[r * 8 + 3 + e * 2]);
            }
            return d;
        }

        public static Dictionary<uint, double> Sum(IEnumerable<Dictionary<uint, double>> shares)
        {
            Dictionary<uint, double> t = new Dictionary<uint, double>();
            foreach (Dictionary<uint, double> s in shares)
                foreach (KeyValuePair<uint, double> kv in s) { double v; t.TryGetValue(kv.Key, out v); t[kv.Key] = v + kv.Value; }
            return t;
        }

        // one field with its share added, in the field's own type (unsigned counters wrap as EA's ++ would)
        public static object Apply(object current, double share)
        {
            if (current is float) return (float)current + (float)share;
            if (current is double) return (double)current + share;
            if (current is int) return unchecked((int)current + (int)Math.Round(share));
            if (current is uint) return unchecked((uint)((long)(uint)current + (long)Math.Round(share)));
            if (current is long) return (long)current + (long)Math.Round(share);
            if (current is ulong) return unchecked((ulong)((long)(ulong)current + (long)Math.Round(share)));
            if (current is short) return unchecked((short)((short)current + (int)Math.Round(share)));
            if (current is ushort) return unchecked((ushort)((ushort)current + (int)Math.Round(share)));
            return null;  // not a numeric field: never shared
        }

        public static bool Numeric(Type t)
        {
            return t == typeof(float) || t == typeof(double) || t == typeof(int) || t == typeof(uint) || t == typeof(long) || t == typeof(ulong)
                || t == typeof(short) || t == typeof(ushort);
        }

        public static double AsDouble(object v) { return Convert.ToDouble(v); }

        // ---- stored Sims from facet rows (EA's CASAgeGenderFlags: Child 4, Teen 8, Elder 0x40, Human 0x100, species 0xCF00) ----
        public const uint kChild = 4, kTeen = 8, kElder = 0x40, kAgeMask = 0x7F, kHuman = 0x100, kSpeciesMask = 0xCF00;
        public const uint kChildOrAbove = 0x7C;

        // a member of Household.SimDescriptions (EA's IsHuman: species Human or none)
        public static bool IsHuman(uint ags) { uint s = ags & kSpeciesMask; return s == kHuman || s == 0; }

        public struct Counts { public int Humans, Elders; }

        // humans and humans whose age is exactly Elder, over the stored Sims' age|gender|species words
        public static Counts Count(IEnumerable<uint> agsOfStored)
        {
            Counts c = new Counts();
            foreach (uint a in agsOfStored) if (IsHuman(a)) { c.Humans++; if ((a & kAgeMask) == kElder) c.Elders++; }
            return c;
        }

        // EA's ratio over EveryHumanSimDescription with the stored humans counted: count / humans, 0 when no human
        public static float Ratio(uint countInWorld, int residentHumans, int storedHumans)
        {
            int n = residentHumans + storedHumans;
            return n == 0 ? 0f : (float)countInWorld / (float)n;
        }

        // the elder density as EA computes it (no zero guard: 0 / 0 is NaN in vanilla too)
        public static float ElderDensity(int residentElders, int storedElders, int residentHumans, int storedHumans)
        {
            return (float)(residentElders + storedElders) / (float)(residentHumans + storedHumans);
        }

        // Secrets' age buckets: 0 child, 1 teen, 2 any other age child or above, -1 not child or above
        public static int SecretsBucket(uint ags)
        {
            if ((ags & kChildOrAbove) == 0) return -1;
            return (ags & kChild) != 0 ? 0 : (ags & kTeen) != 0 ? 1 : 2;
        }

        // EA's draw from a list (RandomUtil.GetRandomObjectFromList): one Sim needs no draw, else GetInt(0, n - 1)
        public delegate int GetInt(int min, int max);
        public static int DrawIndex(int n, GetInt rand) { return n == 1 ? 0 : rand(0, n - 1); }

        // Secrets' five Sims: one child, one teen, one other, one of all, then one of all without those four. Lists hold
        // ids (residents first, then stored Sims; the order does not change the odds). false when EA returns null.
        public static bool SecretsPick(List<ulong> child, List<ulong> teen, List<ulong> other, List<ulong> all, GetInt rand, ulong[] picks)
        {
            if (child.Count == 0 || teen.Count == 0 || other.Count == 0 || all.Count == 0) return false;
            picks[0] = child[DrawIndex(child.Count, rand)];
            picks[1] = teen[DrawIndex(teen.Count, rand)];
            picks[2] = other[DrawIndex(other.Count, rand)];
            picks[3] = all[DrawIndex(all.Count, rand)];
            List<ulong> rest = new List<ulong>(all);
            for (int i = 0; i < 4; i++) rest.Remove(picks[i]);
            if (rest.Count == 0) return false;
            picks[4] = rest[DrawIndex(rest.Count, rand)];
            return true;
        }
    }
}
