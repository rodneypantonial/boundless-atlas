using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using Atlas;

// Offline self-check of mods/atlas/src/FreezeCore.cs (docs/022 §11.2 rule R, §11.3 H3/H5): release rules, stored-time
// shift, the field list against the local static-pass TSV when given, the P-d hide and the decay pull-out, the limiter.
static class FreezeTest
{
    static int sChecks, sFails;
    static void Check(bool ok, string what) { sChecks++; if (!ok) { sFails++; Console.WriteLine("FAIL " + what); } }

    const long D = FreezeCore.kTicksPerDay, Hr = FreezeCore.kTicksPerHour;

    static int Main(string[] args)
    {
        Rules();
        Shifts();
        Table(args.Length > 0 ? args[0] : null);
        HideAndPull();
        Owners();
        LimiterCheck();
        Console.WriteLine("freeze selftest: " + (sFails == 0 ? "PASS" : "FAIL") + " (" + sChecks + " checks, " + sFails + " failed)");
        return sFails == 0 ? 0 : 1;
    }

    static void Rules()
    {
        // classification
        Check(FreezeCore.Classify(true, D, false) == FreezeCore.kR1, "daily repeating is R1");
        Check(FreezeCore.Classify(true, 7 * D, true) == FreezeCore.kR1, "weekly repeating is R1 even on the hour list");
        Check(FreezeCore.Classify(true, 3 * Hr, false) == FreezeCore.kR2, "3-hourly repeating is R2");
        Check(FreezeCore.Classify(false, 0, false) == FreezeCore.kR2, "one-shot off the list is R2");
        Check(FreezeCore.Classify(false, 0, true) == FreezeCore.kR3, "one-shot on the hour list is R3");
        // docs/042 §5.1: an aging alarm due inside the held window fires at the release, one still ahead shifts by H
        Check(FreezeCore.ReleaseDeadline(FreezeCore.kR2, 10 * D + 3 * Hr, 0, 12 * D, 2 * D, true) == 12 * D, "aging alarm due while held: at the release");
        Check(FreezeCore.ReleaseDeadline(FreezeCore.kR2, 13 * D, 0, 12 * D, 2 * D, true) == 15 * D, "aging alarm still ahead: + H");
        Check(FreezeCore.ReleaseDeadline(FreezeCore.kR2, 10 * D + 3 * Hr, 0, 12 * D, 2 * D, false) == 12 * D + 3 * Hr, "other alarm due while held: + H as before");
        Check(FreezeCore.ReleaseDeadline(FreezeCore.kR2, 10 * D, 0, 12 * D, 0, true) == 10 * D, "no hold time: unchanged");
        Check(FreezeCore.Classify(true, 0, false) == FreezeCore.kR2, "repeating with zero period is R2");
        // R2 keeps the remaining time exactly, for any H; two segments equal one of their sum
        long now0 = 100 * D + 5 * Hr, dl = now0 + 3 * Hr;
        foreach (long h in new long[] { 1, 37, Hr, 47 * Hr + 13, 2 * D, 9 * D + 1 })
        {
            long nd = FreezeCore.NewDeadline(FreezeCore.kR2, dl, 0, now0 + h, h);
            Check(nd - (now0 + h) == dl - now0, "R2 remaining unchanged, H=" + h);
            long a = FreezeCore.NewDeadline(FreezeCore.kR2, dl, 0, now0 + h / 3, h / 3);
            Check(FreezeCore.NewDeadline(FreezeCore.kR2, a, 0, now0 + h, h - h / 3) == nd, "R2 additive over two segments, H=" + h);
        }
        // R3 keeps the hour of day and moves by whole days >= H
        foreach (long h in new long[] { 1, Hr, D - 1, D, D + 1, 2 * D, 47 * Hr })
        {
            long nd = FreezeCore.NewDeadline(FreezeCore.kR3, dl, 0, now0 + h, h);
            Check((nd - dl) % D == 0, "R3 whole days, H=" + h);
            Check(nd - dl >= h && nd - dl < h + D, "R3 smallest whole days >= H, H=" + h);
            Check(nd >= now0 + h || dl < now0, "R3 not in the past after release, H=" + h);
        }
        Check(FreezeCore.NewDeadline(FreezeCore.kR3, dl, 0, now0 + 2 * D, 2 * D) == dl + 2 * D, "R3 with H of exactly 2 days = + 2 days");
        // R1: forward by whole periods until it lies in the future, hour kept; a deadline still ahead stays
        long daily = now0 + 4 * Hr;
        long r1 = FreezeCore.NewDeadline(FreezeCore.kR1, daily, D, now0 + 2 * D, 2 * D);
        Check(r1 == daily + 2 * D, "R1 daily over 2 days = + 2 periods");
        Check(FreezeCore.NewDeadline(FreezeCore.kR1, daily, D, now0 + 2 * Hr, 2 * Hr) == daily, "R1 still ahead: unchanged");
        long r1b = FreezeCore.NewDeadline(FreezeCore.kR1, daily, D, now0 + 30 * Hr, 30 * Hr);
        Check(r1b >= now0 + 30 * Hr && (r1b - daily) % D == 0 && r1b - D < now0 + 30 * Hr, "R1 first whole period in the future");
        long weekly = now0 + 3 * D;
        Check(FreezeCore.NewDeadline(FreezeCore.kR1, weekly, 7 * D, now0 + 2 * D, 2 * D) == weekly, "R1 weekly 3 days ahead, H 2 days: unchanged (weekday kept)");
        Check(FreezeCore.NewDeadline(FreezeCore.kR1, weekly, 7 * D, now0 + 5 * D, 5 * D) == weekly + 7 * D, "R1 weekly passed: + 1 week");
        long exact = FreezeCore.NewDeadline(FreezeCore.kR1, daily, D, daily, daily - now0);
        Check(exact == daily, "R1 deadline equal to now stays (fires now)");
        // H = 0 changes nothing
        foreach (int rule in new int[] { FreezeCore.kR1, FreezeCore.kR2, FreezeCore.kR3 })
            Check(FreezeCore.NewDeadline(rule, dl, D, now0, 0) == dl, "H=0 rule R" + rule);
        Check(FreezeCore.WholeDays(0) == 0 && FreezeCore.WholeDays(-5) == 0 && FreezeCore.WholeDays(1) == D && FreezeCore.WholeDays(D) == D && FreezeCore.WholeDays(D + 1) == 2 * D, "WholeDays");
    }

    static void Shifts()
    {
        Check(FreezeCore.ShiftTicks(0, 5 * Hr, false) == 0, "unset DateAndTime stays unset");
        Check(FreezeCore.ShiftTicks(1000, 5 * Hr, false) == 1000 + 5 * Hr, "ticks + H");
        Check(FreezeCore.ShiftTicks(1000, 5 * Hr, true) == 1000 + D, "ticks + whole days");
        Check(FreezeCore.ShiftFloat(0f, 'M', Hr, false) == 0f, "unset float stamp stays");
        Check(FreezeCore.ShiftFloat(float.MinValue, 'M', Hr, false) == float.MinValue, "float.MinValue sentinel stays");
        Check(FreezeCore.ShiftFloat(float.NaN, 'M', Hr, false).Equals(float.NaN), "NaN stays");
        Check(FreezeCore.ShiftFloat(100f, 'M', Hr, false) == 160f, "minutes + 60 for one hour");
        Check(FreezeCore.ShiftFloat(10f, 'H', Hr, false) == 11f, "hours + 1 for one hour");
        Check(FreezeCore.ShiftFloat(10f, 'H', Hr, true) == 34f, "hours + 24 for whole days");
        // the pump's view: elapsed = now - stamp is the same before the hold and after release (float sim minutes)
        Random rnd = new Random(1126);
        int bad = 0;
        for (int i = 0; i < 2000; i++)
        {
            long start = (long)(rnd.NextDouble() * 400 * D), h = 1 + (long)(rnd.NextDouble() * 6 * D);
            float stamp = (float)((start - (long)(rnd.NextDouble() * 30 * 37.5)) / 37.5);
            float nowBefore = (float)(start / 37.5), nowAfter = (float)((start + h) / 37.5);
            float shifted = FreezeCore.ShiftFloat(stamp, 'M', h, false);
            double e0 = nowBefore - stamp, e1 = nowAfter - shifted;
            double ulp = Math.Pow(2, Math.Floor(Math.Log(nowAfter, 2)) - 23);
            if (Math.Abs(e0 - e1) > 4 * ulp) bad++;  // three float roundings (stamp, now, shift): within 4 steps of the float at that size
        }
        Check(bad == 0, "pump elapsed preserved within float resolution (" + bad + " of 2000 off)");
        Check(FreezeCore.FloatClose(1f, 1f) && FreezeCore.FloatClose(15000f, 15000.001f) && !FreezeCore.FloatClose(1f, 1.1f), "FloatClose");
    }

    static void Table(string tsvDir)
    {
        List<FreezeCore.FieldRow> rows = FreezeCore.Parse(FreezeCore.kFields), pairs = FreezeCore.Parse(FreezeCore.kPairFields);
        Check(rows.Count == 96, "96 shift fields (" + rows.Count + ")");
        Check(rows.Count + FreezeCore.kSkipped.Length == 99, "96 + 3 skipped = the 99 of §11.3");
        Check(pairs.Count == 14, "14 pair fields");
        Dictionary<string, bool> seen = new Dictionary<string, bool>();
        int days = 0;
        foreach (FreezeCore.FieldRow r in rows) { string k = r.Type + "." + r.Field; Check(!seen.ContainsKey(k), "unique " + k); seen[k] = true; if (r.Days) days++; }
        Check(days == 7, "7 whole-day fields (" + days + ")");
        Check(seen.ContainsKey("SimUpdate.mLastTime") && seen.ContainsKey("Autonomy.mLastTime") && seen.ContainsKey("BuffInstance.mStartTime"), "the pump and update-task stamps and buff start are listed");
        Check(!seen.ContainsKey("MidlifeCrisisManager.mLastUpdatedDate") && !seen.ContainsKey("SimDescription.mReturnTime") && !seen.ContainsKey("Opportunity.OpportunityDateAndTime") && !seen.ContainsKey("HistoryNode.mTime"), "the four must-stay fields are not shifted (V-022-51)");
        try { FreezeCore.Parse(new string[] { "A|b|X|exact" }); Check(false, "bad kind refused"); } catch (FormatException) { Check(true, ""); }
        try { FreezeCore.Parse(new string[] { "A|b|D|weeks" }); Check(false, "bad mode refused"); } catch (FormatException) { Check(true, ""); }
        Check(FreezeCore.kHourOfDayCallbacks.Length == 13, "13 hour-of-day callbacks");
        Check(FreezeCore.IsHourOfDay("Gig", "ShowGigLateTns") && !FreezeCore.IsHourOfDay("Gig", "ShowGigLate") && !FreezeCore.IsHourOfDay("Sim", "Gig.ShowGigLateTns"), "IsHourOfDay exact match");
        if (tsvDir == null) { Console.WriteLine("freeze selftest: no TSV folder given, the field list was not compared with the static pass"); return; }
        string tsv = Path.Combine(tsvDir, "h3-fields.tsv");
        if (!File.Exists(tsv)) { Console.WriteLine("freeze selftest: " + tsv + " not found, the field list was not compared"); return; }
        Dictionary<string, bool> pairSeen = new Dictionary<string, bool>();
        foreach (FreezeCore.FieldRow r in pairs) pairSeen[r.Type + "." + r.Field] = true;
        string[] lines = File.ReadAllLines(tsv);
        int y = 0, yp = 0;
        for (int i = 1; i < lines.Length; i++)
        {
            string[] c = lines[i].Split('\t');
            if (c.Length < 6) continue;
            string type = c[0], field = c[1];
            if (field.Contains(".")) { type = field.Substring(0, field.IndexOf('.')); field = field.Substring(field.IndexOf('.') + 1); }
            string k = type + "." + field;
            bool skipped = false;
            foreach (string s in FreezeCore.kSkipped) if (s.StartsWith(k + ":")) skipped = true;
            if (c[5] == "Y") { y++; Check(seen.ContainsKey(k) || skipped, "TSV shift row listed: " + k); }
            else if (c[5] == "Y-pair") { yp++; Check(pairSeen.ContainsKey(k), "TSV pair row listed: " + k); }
            else Check(!seen.ContainsKey(k) && !pairSeen.ContainsKey(k), "TSV no-shift row not listed: " + k);
            if (seen.ContainsKey(k))
            {
                string want = c[3] == "DateAndTime" ? "D" : c[3] == "long" ? "T" : "MH";
                foreach (FreezeCore.FieldRow r in rows) if (r.Type + "." + r.Field == k) Check(want.IndexOf(r.Kind) >= 0, "kind of " + k + " matches the TSV type " + c[3]);
            }
        }
        Check(y == 99 && yp == 14, "TSV has 99 shift and 14 pair rows (" + y + ", " + yp + ")");
    }

    // stand-ins for the game types the owner walk meets (names as in the game)
    class Desc { public ulong Id; public Desc(ulong id) { Id = id; } }
    class Career { public Desc OwnerDescription; public Desc mBoss; public List<Desc> mCoworkers = new List<Desc>(); }
    class Rel { public Desc SimDescriptionA, SimDescriptionB; }
    class Opp { public Desc Actor; public Desc mTargetSim; }
    class Gig { public Career mCareer; public Desc mCustomer; }
    class Aging { public Desc SimDescription; }
    class Helper { public Desc mBoss; public Career mCareer; public Desc mOwner; }

    static void Owners()
    {
        Desc a = new Desc(7), b = new Desc(9);  // A (id 7) held, B (id 9) not
        FreezeCore.Ident ident = delegate(object o, out ulong id)
        {
            id = 0;
            Desc d = o as Desc;
            if (d == null) return o is Rel;  // a relationship is a terminal of its own: never an owner
            if (d.Id == 7) id = 7;
            return true;
        };
        FreezeCore.Follow follow = delegate(Type t) { return t == typeof(Career); };
        Dictionary<Type, System.Reflection.FieldInfo[]> cache = new Dictionary<Type, System.Reflection.FieldInfo[]>();
        Career ca = new Career(); ca.OwnerDescription = a;
        Career cb = new Career(); cb.OwnerDescription = b; cb.mBoss = a; cb.mCoworkers.Add(a);
        Check(FreezeCore.Owner(ca, ident, follow, cache, 0) == 7, "A's career belongs to A");
        Check(FreezeCore.Owner(cb, ident, follow, cache, 0) == 0, "B's career with Boss = A and coworker A stays live");
        Career cn = new Career(); cn.mBoss = a; cn.mCoworkers.Add(a);
        Check(FreezeCore.Owner(cn, ident, follow, cache, 0) == 0, "a career with no owner but Boss = A does not link");
        Rel r = new Rel(); r.SimDescriptionA = b; r.SimDescriptionB = a;
        Check(FreezeCore.Owner(r, ident, follow, cache, 0) == 0, "a relationship never links (SimDescriptionB = A)");
        Rel r2 = new Rel(); r2.SimDescriptionA = a; r2.SimDescriptionB = b;
        Check(FreezeCore.Owner(r2, ident, follow, cache, 0) == 0, "a relationship never links (SimDescriptionA = A)");
        Opp oa = new Opp(); oa.Actor = a; oa.mTargetSim = b;
        Opp ob = new Opp(); ob.Actor = b; ob.mTargetSim = a;
        Check(FreezeCore.Owner(oa, ident, follow, cache, 0) == 7, "A's opportunity (Actor = A) belongs to A");
        Check(FreezeCore.Owner(ob, ident, follow, cache, 0) == 0, "B's opportunity targeting A stays live");
        Gig ga = new Gig(); ga.mCareer = ca; ga.mCustomer = b;
        Gig gb = new Gig(); gb.mCareer = cb; gb.mCustomer = a;
        Check(FreezeCore.Owner(ga, ident, follow, cache, 0) == 7, "a gig of A's career belongs to A (owned container)");
        Check(FreezeCore.Owner(gb, ident, follow, cache, 0) == 0, "a gig of B's career with customer A stays live");
        Aging ag = new Aging(); ag.SimDescription = a;
        Check(FreezeCore.Owner(ag, ident, follow, cache, 0) == 7, "A's aging state belongs to A");
        Helper hb = new Helper(); hb.mOwner = b; hb.mCareer = ca; hb.mBoss = a;
        Check(FreezeCore.Owner(hb, ident, follow, cache, 0) == 0, "the object's own Sim (mOwner = B) decides before any container");
        Check(FreezeCore.Owner(a, ident, follow, cache, 0) == 7 && FreezeCore.Owner(b, ident, follow, cache, 0) == 0, "Sims by identity");
        Check(!FreezeCore.IsOwnerField("mBoss") && !FreezeCore.IsOwnerField("SimDescriptionB") && !FreezeCore.IsOwnerField("mTargetSim")
            && !FreezeCore.IsOwnerField("mCoworkers") && FreezeCore.IsOwnerField("OwnerDescription") && FreezeCore.IsOwnerField("<>4__this"), "owner field names");
    }

    static void HideAndPull()
    {
        // P-d: a held item leaves every list it is in and comes back at its index; nested hide is a no-op; a list the call
        // changed meanwhile still gets the item back once
        ArrayList all = new ArrayList(new object[] { "a", "B", "c", "d" }), humans = new ArrayList(new object[] { "B", "c" }), pets = new ArrayList();
        FreezeCore.HideToken t = FreezeCore.Hide(new IList[] { all, humans, pets }, new object[] { "B" });
        Check(!all.Contains("B") && !humans.Contains("B") && t.Lists.Count == 2, "hidden from both lists");
        FreezeCore.HideToken t2 = FreezeCore.Hide(new IList[] { all, humans, pets }, new object[] { "B" });
        Check(t2.Lists.Count == 0, "nested hide finds nothing");
        FreezeCore.Unhide(t2, null);
        all.Add("e");
        FreezeCore.Unhide(t, null);
        Check(all.IndexOf("B") == 1 && humans.IndexOf("B") == 0 && all.Count == 5 && humans.Count == 2, "back at the same index");
        FreezeCore.Unhide(t, null);
        Check(all.Count == 5, "a second unhide adds nothing");
        humans.Remove("c");
        FreezeCore.HideToken t3 = FreezeCore.Hide(new IList[] { humans }, new object[] { "B" });
        humans.Clear();
        FreezeCore.Unhide(t3, null);
        Check(humans.Count == 1 && (string)humans[0] == "B", "index clamped when the call shrank the list");
        FreezeCore.Unhide(null, null);
        // the call moved the item to another household: owns says no, it is not put back, and the skip is counted
        ArrayList mine = new ArrayList(new object[] { "x", "B" });
        FreezeCore.HideToken t4 = FreezeCore.Hide(new IList[] { mine }, new object[] { "B" });
        int skipped = FreezeCore.Unhide(t4, delegate(IList l, object it) { return false; });
        Check(skipped == 1 && !mine.Contains("B"), "unhide skips a list the household no longer owns");
        FreezeCore.HideToken t5 = FreezeCore.Hide(new IList[] { mine }, new object[] { "x" });
        Check(FreezeCore.Unhide(t5, delegate(IList l, object it) { return ReferenceEquals(l, mine); }) == 0 && mine.Contains("x"), "unhide puts back when still owned");

        // decay pull-out: held 2 out of a symmetric table of 1..4 (2 with 1, 3 and 4; 1 with 3); held 4 too in a second run
        foreach (bool both in new bool[] { false, true })
        {
            Dictionary<int, Dictionary<int, string>> tab = new Dictionary<int, Dictionary<int, string>>();
            Action<int, int> link = delegate(int x, int z)
            {
                if (!tab.ContainsKey(x)) tab[x] = new Dictionary<int, string>();
                if (!tab.ContainsKey(z)) tab[z] = new Dictionary<int, string>();
                string rel = x + "-" + z; tab[x][z] = rel; tab[z][x] = rel;
            };
            link(1, 2); link(2, 3); link(2, 4); link(1, 3); link(3, 4);
            Dictionary<int, string> row2 = tab[2];
            List<int> keyOrder = new List<int>(tab.Keys);
            Predicate<int> held = delegate(int k) { return k == 2 || (both && k == 4); };
            FreezeCore.PullToken<int, string> p = FreezeCore.PullOut(tab, held);
            bool none = true;
            foreach (KeyValuePair<int, Dictionary<int, string>> kv in tab)
                foreach (int o in kv.Value.Keys) if (held(kv.Key) || held(o)) none = false;
            Check(none, "no held pair visible during the pass (both=" + both + ")");
            Check(tab[1].ContainsKey(3) && (both || tab[3].ContainsKey(4)), "pairs without a held member stay (both=" + both + ")");
            tab[1].Remove(3); tab[3].Remove(1);  // the pass drops a decayed pair meanwhile
            FreezeCore.PutBack(tab, p);
            Check(ReferenceEquals(tab[2], row2) && tab[2].Count == 3, "held row object back with its pairs (both=" + both + ")");
            Check(tab[1].ContainsKey(2) && tab[3].ContainsKey(2) && tab[4].ContainsKey(2) && tab[3].ContainsKey(4) && tab[4].ContainsKey(3), "partners' rows have the held pairs again (both=" + both + ")");
            Check(!tab[1].ContainsKey(3), "a pair the pass dropped stays dropped (both=" + both + ")");
            Check(string.Join(",", new List<int>(tab.Keys).ConvertAll(delegate(int k) { return k.ToString(); }).ToArray()) == string.Join(",", keyOrder.ConvertAll(delegate(int k) { return k.ToString(); }).ToArray()), "outer key order unchanged (both=" + both + ")");
        }
    }

    static void LimiterCheck()
    {
        FreezeCore.Limiter l = new FreezeCore.Limiter(5);
        int allowed = 0;
        for (int i = 0; i < 12; i++) if (l.Allow("x")) allowed++;
        Check(allowed == 5 && l.Allow("y"), "first 5 per key");
        Check(l.Summary() == "x +7", "summary counts the rest (" + l.Summary() + ")");
        l.Reset();
        Check(l.Allow("x") && l.Summary() == "none", "reset");
    }
}
