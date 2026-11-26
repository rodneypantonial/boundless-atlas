using System;
using System.Collections.Generic;
using Atlas;

// Offline self-check of mods/atlas/src/SeedCore.cs (sims-3-modernization docs/361 P1): the mix against docs/345 §8.2,
// determinism and golden vectors of G for pg 1, closed form in time, the sidecar round trip, version and pg bumps, and
// the load-time repair decisions. "--print" prints the golden values instead of checking them (only to set a new pg).
static class SeedTest
{
    static int sChecks, sFails;
    static void Check(bool ok, string what) { sChecks++; if (!ok) { sFails++; Console.WriteLine("FAIL " + what); } }

    const long D = SeedCore.kTicksPerDay;
    const ulong WS = 0x9c41d2e07b53a611UL;

    static int Main(string[] args)
    {
        bool print = args.Length > 0 && args[0] == "--print";
        Mix();
        Golden(print);
        Culture();
        Determinism();
        TimeForm();
        Sidecar();
        Versions();
        Repair();
        Console.WriteLine("seedsims selftest: " + (sFails == 0 ? "PASS" : "FAIL") + " (" + sChecks + " checks, " + sFails + " failed)");
        return sFails == 0 ? 0 : 1;
    }

    static void Mix()
    {
        // docs/345 §8.2 test vector: same mix, same three-step seed shape
        Check(SeedCore.M(0) == 0xe220a8397b1dcdafUL, "M(0)");
        Check(SeedCore.LotSeed(WS, 7215113988226514UL, 1) == 0x2aebc8589dd9f080UL, "seed vector of docs/345 §8.2");
        Check(SeedCore.Range(0xa0fea6b83f171b02UL, 90) == 56, "range(90) vector of docs/345 §8.2");
        Check(SeedCore.SelfCheck() == null, "in-game self-check passes offline");
        Check(SeedCore.LotSeed(WS, 1, 1) != SeedCore.LotSeed(WS, 1, 2), "pg is mixed into the lot seed");
        Check(SeedCore.LotSeed(WS, 1, 1) != SeedCore.LotSeed(WS, 2, 1), "lot is mixed into the lot seed");
    }

    // frozen for pg 1: a change here is a new pg, never an edit of these values
    static readonly ulong[] kLots = { 1, 2, 3, 0xE000000000000123UL, 0x00A1B2C3D4E5F607UL };
    static readonly long[] kTimes = { 0, 13 * D + 777, 200 * D };
    static readonly string[] kGoldenHash = {
        "7b0ed31f94eb544a", "ed4204f5bf86fbf5", "65ad4d0e7313d9e6",  // lot 1, t 0 / 13 d + 777 / 200 d
        "d427ee2149783fb2", "8eb8f7e8b1094742", "1c6474090bb19612",  // lot 2
        "2e10acf1a7b7b562", "1c62f76a468afdc3", "4a1637e13f851914",  // lot 3
        "517b459fb5100529", "ea2d54af992679cd", "22173400d57dbc22",  // lot 0xE000000000000123
        "5368b6b086eeae92", "c11524ebfb9755bf", "3d1e8c9213b51c3f" };  // lot 0x00A1B2C3D4E5F607
    const string kGoldenPop = "beedcdd35b152edc/337";  // 200 lots (7919 * 1..200) at 31 d: hash / living members

    static void Golden(bool print)
    {
        int k = 0;
        foreach (ulong lot in kLots)
            foreach (long t in kTimes)
            {
                string h = SeedCore.Hex16(SeedCore.Fnv(SeedCore.Generate(WS, lot, t, 1).ToLine(), SeedCore.kFnvBasis));
                if (print) Console.WriteLine("        \"" + h + "\",  // lot " + lot + " t " + t);
                else Check(k < kGoldenHash.Length && kGoldenHash[k] == h, "golden spec lot " + lot + " t " + t + ": " + h);
                k++;
            }
        List<ulong> lots = new List<ulong>(); for (ulong i = 1; i <= 200; i++) lots.Add(i * 7919);
        int sims;
        string pop = SeedCore.Hex16(SeedCore.PopulationHash(WS, lots, 31 * D, 1, out sims)) + "/" + sims;
        if (print) Console.WriteLine("    const string kGoldenPop = \"" + pop + "\";");
        else Check(pop == kGoldenPop, "golden population 200 lots: " + pop);
        if (print) Console.WriteLine("    sample: " + SeedCore.Generate(WS, 3, 13 * D, 1).ToLine());
    }

    // numbers are written invariant: a locale with another minus sign changes nothing (GenStart is negative)
    static void Culture()
    {
        System.Globalization.CultureInfo was = System.Threading.Thread.CurrentThread.CurrentCulture;
        System.Globalization.CultureInfo c = (System.Globalization.CultureInfo)System.Globalization.CultureInfo.InvariantCulture.Clone();
        c.NumberFormat.NegativeSign = "~";
        string a = SeedCore.Generate(WS, 3, 13 * D, 1).ToLine();
        System.Threading.Thread.CurrentThread.CurrentCulture = c;
        try
        {
            Check(SeedCore.Generate(WS, 3, 13 * D, 1).ToLine() == a && a.Contains("start=-"), "spec line independent of the locale");
            Check(SeedCore.SelfCheck() == null, "golden vector under a foreign locale");
            List<SeedCore.World> ws = new List<SeedCore.World>(); ws.Add(W("SunsetValley", -5, 3, WS, 1));
            Check(SeedCore.Format("w", "k", ws).Contains("\"ticks\":\"-5\""), "sidecar numbers invariant");
        }
        finally { System.Threading.Thread.CurrentThread.CurrentCulture = was; }
    }

    static void Determinism()
    {
        for (ulong lot = 1; lot < 400; lot += 3)
        {
            string a = SeedCore.Generate(WS, lot, 40 * D + 5, 1).ToLine(), b = SeedCore.Generate(WS, lot, 40 * D + 5, 1).ToLine();
            Check(a == b, "same inputs, same bytes, lot " + lot);
        }
        Check(SeedCore.Generate(WS, 5, 40 * D, 1).ToLine() != SeedCore.Generate(WS ^ 1, 5, 40 * D, 1).ToLine(), "other world seed, other household");
        // shape rules over many lots
        int members = 0, households = 0;
        for (ulong lot = 1; lot <= 2000; lot++)
        {
            SeedCore.Household h = SeedCore.Generate(WS, lot * 104729, 17 * D, 1);
            households++;
            Dictionary<ulong, bool> ids = new Dictionary<ulong, bool>();
            foreach (SeedCore.Member m in h.Members)
            {
                members++;
                Check((m.Id & 1) == 1, "generated id has bit 0 set");
                Check(!ids.ContainsKey(m.Id), "ids distinct in a household"); ids[m.Id] = true;
                Check(m.AgeDays >= 0 && m.AgeDays < SeedCore.kLifespanDays, "living member inside the lifespan");
                Check(m.Traits.Length >= 2 && m.Traits.Length <= 5, "trait count");
                for (int i = 0; i < m.Traits.Length; i++) for (int j = 0; j < i; j++) Check(m.Traits[i] != m.Traits[j], "traits distinct");
                Check(m.Career == 0 || m.Stage == 4 || m.Stage == 5, "career only for young adults and adults");
                Check(m.Level >= 0 && m.Level <= SeedCore.kCareerTop, "career level range");
                Check(m.Looks >= 0 && m.Looks < SeedCore.kLooksPool, "looks index in the pool");
            }
            Check(h.Funds >= 1000 && h.Funds <= 19000, "funds band");
        }
        Check(members > households, "households have members (" + members + " in " + households + ")");
        if (sChecks > 0 && sFails > 50) Console.WriteLine("(many shape failures)");
    }

    static void TimeForm()
    {
        // inside one generation: same ids, ages step with whole days, traits only grow
        for (ulong lot = 10; lot < 60; lot++)
        {
            SeedCore.Household a = SeedCore.Generate(WS, lot, 0, 1);
            long t2 = a.GenStart + 3 * D;
            if (t2 < 0) continue;
            SeedCore.Household b = SeedCore.Generate(WS, lot, t2, 1);
            if (b.Gen != a.Gen) continue;
            Check(a.GenStart <= 0 && a.GenStart > -SeedCore.kGenTicks, "gen start bounds");
            foreach (SeedCore.Member mb in b.Members)
                foreach (SeedCore.Member ma in a.Members)
                    if (ma.Slot == mb.Slot)
                    {
                        Check(ma.Id == mb.Id, "id stable inside a generation");
                        Check(mb.AgeDays - ma.AgeDays == (int)((t2 - a.GenStart) / D) - (int)((0 - a.GenStart) / D), "age steps with whole days");
                        for (int i = 0; i < ma.Traits.Length; i++) Check(mb.Traits[i] == ma.Traits[i], "traits kept while aging");
                    }
            SeedCore.Household c = SeedCore.Generate(WS, lot, a.GenStart + SeedCore.kGenTicks, 1);
            Check(c.Gen == a.Gen + 1, "next generation one lifespan later");
            Check(SeedCore.Generate(WS, lot, a.GenStart + SeedCore.kGenTicks - 1, 1).Gen == a.Gen, "last tick still the old generation");
        }
        Check(SeedCore.Generate(WS, 9, -5, 1).ToLine() == SeedCore.Generate(WS, 9, 0, 1).ToLine(), "negative time is time 0");
        bool threw = false;
        try { SeedCore.Generate(WS, 9, 0, 2); } catch (ArgumentException) { threw = true; }
        Check(threw, "unbuilt pg refused");
    }

    static SeedCore.World W(string name, long ticks, int sims, ulong seed, int pg)
    {
        SeedCore.World w = new SeedCore.World(); w.Name = name; w.Ticks = ticks; w.Sims = sims; w.Seed = seed; w.Pg = pg; w.Hash = 0x1234UL; w.Lots = 7;
        return w;
    }

    static void Sidecar()
    {
        List<SeedCore.World> ws = new List<SeedCore.World>();
        ws.Add(W("SunsetValley", 1834200, 212, WS, 1));
        ws.Add(W("Bridgeport", 99, 300, 0xFFFFFFFFFFFFFFFFUL, 1));
        string f = SeedCore.Format("0.1.0-seed1", "00000000deadbeef", ws);
        List<SeedCore.World> back;
        Check(SeedCore.Parse(f, out back) == "ok", "round trip parses");
        Check(back.Count == 2 && back[0].Name == "Bridgeport" && back[1].Name == "SunsetValley", "blocks sorted by world name");
        Check(back[1].Ticks == 1834200 && back[1].Sims == 212 && back[1].Seed == WS && back[1].Pg == 1 && back[1].Hash == 0x1234UL && back[1].Lots == 7, "fields round trip");
        Check(back[0].Seed == 0xFFFFFFFFFFFFFFFFUL, "full 64-bit seed round trips");
        Check(SeedCore.Format("0.1.0-seed1", "00000000deadbeef", back) == f, "format(parse(x)) == x, byte for byte");
        Check(f.IndexOf('\r') < 0 && f.EndsWith("\n"), "LF line ends");
        // integrity
        List<SeedCore.World> x;
        Check(SeedCore.Parse(null, out x) == "missing", "no file = missing");
        Check(SeedCore.Parse("", out x) == "bad", "empty = bad");
        Check(SeedCore.Parse(f.Replace("212", "213"), out x) == "bad", "changed byte = bad (crc)");
        Check(SeedCore.Parse(f.Substring(0, f.Length - 10), out x) == "bad", "truncated = bad");
        Check(SeedCore.Parse(f.Substring(0, f.Length - 1), out x) == "bad", "no final LF = bad");
        Check(SeedCore.Parse(new string('x', SeedCore.kMaxFileBytes + 1), out x) == "bad", "too big = bad");
        // stamp
        SeedCore.World st;
        Check(SeedCore.Resolve(f, "SunsetValley", 1834200, 212, 77, out st) == "ok" && st.Seed == WS && st.Pg == 1, "stamp equal: seed kept");
        Check(SeedCore.Resolve(f, "SunsetValley", 1834201, 212, 77, out st) == "stale" && st.Seed == WS && st.Pg == 1 && st.Hash == 0, "ticks differ: stale, seed and pg kept, no hash to compare");
        Check(SeedCore.Resolve(f, "SunsetValley", 1834200, 211, 77, out st) == "stale" && st.Seed == WS && st.Hash == 0, "description count differs: stale, seed kept");
        // travel and return: the home block was written at the departure save; back home the clock and the count moved
        Check(SeedCore.Resolve(f, "SunsetValley", 1834200 + 3 * D, 214, 77, out st) == "stale" && st.Seed == WS, "travel return: same game and world, seed kept");
        Check(SeedCore.Resolve(f, "Bridgeport", 5, 5, 77, out st) == "stale" && st.Seed == 0xFFFFFFFFFFFFFFFFUL, "each world keeps its own seed");
        Check(SeedCore.Resolve(f, "Riverview", 5, 5, 77, out st) == "missing" && st.Seed == 77 && st.Pg == SeedCore.kPgNewest, "no block for this world: missing, new seed, newest pg");
        Check(SeedCore.Resolve(null, "SunsetValley", 1, 1, 77, out st) == "missing", "no file: missing");
        // merge at a save keeps the other worlds
        SeedCore.World cur = W("SunsetValley", 2000000, 215, WS, 1);
        List<SeedCore.World> m = SeedCore.Merge(f, cur);
        Check(m.Count == 2, "merge keeps the other world");
        string f2 = SeedCore.Format("0.1.0-seed1", "00000000deadbeef", m);
        Check(SeedCore.Resolve(f2, "SunsetValley", 2000000, 215, 77, out st) == "ok" && st.Seed == WS, "after the save: same seed, new stamp");
        Check(SeedCore.Resolve(f2, "Bridgeport", 99, 300, 77, out st) == "ok" && st.Seed == 0xFFFFFFFFFFFFFFFFUL, "other world untouched");
        Check(SeedCore.Merge("garbage\n", cur).Count == 1, "unreadable old file contributes nothing");
        Check(SeedCore.Clean("Sun\"set\\Vé") == "Sun_set_V_", "names cleaned to ASCII");
    }

    static string Rewrite(string body)
    {
        return body + "{\"t\":\"Z\",\"lines\":" + (body.Split('\n').Length - 1) + ",\"crc\":\"" + SeedCore.Crc32(body).ToString("x8") + "\"}\n";
    }

    static void Versions()
    {
        SeedCore.World st; List<SeedCore.World> x;
        // a newer writer that an old reader can still read (min 1), with an extra field and one extra line in the block
        string newer = Rewrite("{\"atlasSeed\":3,\"min\":1,\"writer\":\"9\",\"key\":\"k\",\"worlds\":1,\"extra\":5}\n"
            + "{\"t\":\"W\",\"w\":\"SunsetValley\",\"ticks\":\"10\",\"sims\":4,\"seed\":\"" + SeedCore.Hex16(WS) + "\",\"mv\":{\"pg\":1,\"zz\":2},\"new\":1,\"n\":1}\n"
            + "{\"t\":\"Q\",\"later\":1}\n");
        Check(SeedCore.Parse(newer, out x) == "ok", "newer container with min 1: readable, unknown fields and lines skipped");
        Check(SeedCore.Resolve(newer, "SunsetValley", 10, 4, 77, out st) == "ok" && st.Seed == WS, "newer container: seed kept");
        string tooNew = Rewrite("{\"atlasSeed\":2,\"min\":2,\"writer\":\"9\",\"key\":\"k\",\"worlds\":0}\n");
        Check(SeedCore.Parse(tooNew, out x) == "version", "min above the reader: version");
        Check(SeedCore.Resolve(tooNew, "SunsetValley", 10, 4, 77, out st) == "version" && st.Seed == 77, "version: new seed");
        // a world created by a newer generator: stand down, nothing generated, file left alone
        string pg2 = Rewrite("{\"atlasSeed\":1,\"min\":1,\"writer\":\"9\",\"key\":\"k\",\"worlds\":1}\n"
            + "{\"t\":\"W\",\"w\":\"SunsetValley\",\"ticks\":\"10\",\"sims\":4,\"seed\":\"" + SeedCore.Hex16(WS) + "\",\"mv\":{\"pg\":2},\"n\":0}\n");
        Check(SeedCore.Resolve(pg2, "SunsetValley", 10, 4, 77, out st) == "pgnew" && st.Pg == 2, "pg newer than this build: pgnew (stand down)");
        Check(SeedCore.Resolve(pg2, "SunsetValley", 11, 4, 77, out st) == "pgnew", "pgnew wins over a stale stamp (a newer build owns the file)");
        string pg0 = pg2.Replace("{\"pg\":2}", "{\"pg\":0}");
        Check(SeedCore.Resolve(Rewrite(pg0.Substring(0, pg0.LastIndexOf("{\"t\":\"Z\"", StringComparison.Ordinal))), "SunsetValley", 10, 4, 77, out st) == "bad", "pg 0: bad");
        // a world keeps the pg its file names: an older pg in the file is used as is
        Check(SeedCore.Resolve(SeedCore.Format("w", "k", new List<SeedCore.World> { W("SunsetValley", 10, 4, WS, 1) }), "SunsetValley", 10, 4, 77, out st) == "ok" && st.Pg == 1, "file pg kept");
        Check(Rewrite("{\"atlasSeed\":1,\"min\":1,\"writer\":\"9\",\"key\":\"k\",\"worlds\":2}\n").Length > 0 && SeedCore.Parse(Rewrite("{\"atlasSeed\":1,\"min\":1,\"writer\":\"9\",\"key\":\"k\",\"worlds\":2}\n"), out x) == "bad", "block count above the lines: bad");
    }

    static void Repair()
    {
        // household first: the household's lot is never a slot, whatever else holds; unknown scope is passed as household
        Check(SeedCore.SlotAction(true, true, false, false) == SeedCore.kSkipHousehold, "household lot skipped");
        Check(SeedCore.SlotAction(false, true, true, true) == SeedCore.kSkipHousehold, "household wins over every other reason");
        Check(SeedCore.SlotAction(false, false, false, false) == SeedCore.kSkipNotResidential, "community lot skipped");
        Check(SeedCore.SlotAction(true, false, true, false) == SeedCore.kSkipEa, "EA household on the lot (promoted or moved in without the mod): left to EA");
        Check(SeedCore.SlotAction(true, false, false, true) == SeedCore.kSkipCollide, "EA Sim with one of our ids: unknown origin, never regenerated or removed");
        Check(SeedCore.SlotAction(true, false, false, false) == SeedCore.kGen, "empty residential lot: generated");
        // there is no remove action: every outcome either generates on an empty lot or leaves the lot to EA
        Check(SeedCore.kSlotName.Length == 5, "five outcomes, none removes");
        // planned ids cover every living member, so the collision test sees all of them
        for (ulong lot = 1; lot < 300; lot++)
        {
            List<ulong> ids = SeedCore.PlannedIds(WS, lot, 25 * D, 1);
            foreach (SeedCore.Member m in SeedCore.Generate(WS, lot, 25 * D, 1).Members) Check(ids.Contains(m.Id), "planned ids hold member " + m.Id);
        }
        // the no-mod round: load without the mod and no save leaves the file and the stamp as they were (ok, same
        // seed); a save made without the mod moves the stamp: stale, the seed is kept (the strangers stay the same)
        List<SeedCore.World> ws = new List<SeedCore.World> { W("SunsetValley", 5000, 150, WS, 1) };
        string f = SeedCore.Format("w", "k", ws);
        SeedCore.World st;
        Check(SeedCore.Resolve(f, "SunsetValley", 5000, 150, 77, out st) == "ok" && st.Seed == WS, "no-mod load without save: seed kept");
        Check(SeedCore.Resolve(f, "SunsetValley", 9000, 150, 77, out st) == "stale" && st.Seed == WS, "no-mod save: stale, seed kept");
        Check(SeedCore.Resolve("garbage\n", "SunsetValley", 9000, 150, 77, out st) == "bad" && st.Seed == 77, "only a lost or broken file draws a new seed");
    }
}
