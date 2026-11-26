using System;
using System.Collections.Generic;
using Atlas;

// Offline self-check of mods/atlas/src/ParkCore.cs (docs/042): the refusal order (selected and unknown scope never
// parked), the safe point, the hidden-flag defer rule, and the RG-3 placement file (round trip, stale, world, version,
// format, limits).
static class ParkTest
{
    static int sChecks, sFails;
    static void Check(bool ok, string what) { sChecks++; if (!ok) { sFails++; Console.WriteLine("FAIL " + what); } }

    static int Main()
    {
        Refusals();
        SafePoint();
        HiddenRule();
        PlaceFile();
        Console.WriteLine("park selftest: " + (sFails == 0 ? "PASS" : "FAIL") + " (" + sChecks + " checks, " + sFails + " failed)");
        return sFails == 0 ? 0 : 1;
    }

    static void Refusals()
    {
        // on, known, activeHousehold, selected, parked, pending, inWorld, hiddenAlready
        Check(ParkCore.Refuse(true, true, true, false, false, false, true, false) == null, "a plain household member may be parked");
        Check(ParkCore.Refuse(false, true, true, false, false, false, true, false) == "off", "off first");
        Check(ParkCore.Refuse(true, false, true, false, false, false, true, false) == "unknown-scope", "unknown scope is never parked");
        Check(ParkCore.Refuse(true, false, false, true, false, false, false, false) == "unknown-scope", "unknown scope wins over every later reason");
        Check(ParkCore.Refuse(true, true, false, false, false, false, true, false) == "not-active-household", "another household is never parked");
        Check(ParkCore.Refuse(true, true, true, true, false, false, true, false) == "selected", "the selected Sim is never parked");
        Check(ParkCore.Refuse(true, true, true, true, true, true, false, true) == "selected", "selected wins over parked, pending, world, hidden");
        Check(ParkCore.Refuse(true, true, true, false, true, false, true, false) == "already-parked", "parked twice refused");
        Check(ParkCore.Refuse(true, true, true, false, false, true, true, false) == "already-pending", "a second request refused");
        Check(ParkCore.Refuse(true, true, true, false, false, false, false, false) == "not-in-world", "a Sim out of the world (rabbit hole, travel) refused");
        Check(ParkCore.Refuse(true, true, true, false, false, false, true, true) == "hidden-already", "a Sim hidden by EA is not taken over");
        // every combination: selected or unknown never yields null
        int bad = 0;
        for (int m = 0; m < 256; m++)
        {
            bool[] b = new bool[8];
            for (int i = 0; i < 8; i++) b[i] = (m & (1 << i)) != 0;
            string r = ParkCore.Refuse(b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
            if ((b[3] || !b[1] || !b[2]) && r == null) bad++;
        }
        Check(bad == 0, "no combination with selected, unknown scope or another household is allowed (" + bad + ")");
    }

    static void SafePoint()
    {
        Check(ParkCore.Safe(0, false, false, true), "empty queue, idle, standing: safe");
        Check(!ParkCore.Safe(1, false, false, true), "a queued interaction: wait");
        Check(!ParkCore.Safe(0, true, false, true), "a running interaction: wait");
        Check(!ParkCore.Safe(0, false, true, true), "routing: wait");
        Check(!ParkCore.Safe(0, false, false, false), "sitting, sleeping, carried: wait");
    }

    static void HiddenRule()
    {
        Check(ParkCore.Hidden(0) == 1, "visible -> Model");
        Check(ParkCore.Hidden(1) == 1, "idempotent");
        Check(ParkCore.Hidden(2) == 3 && ParkCore.Hidden(4) == 5, "other bits kept");
        // restore = the last value EA wrote while parked; FadeIn's write (flags & ~Model) keeps the object hidden now
        uint deferred = 0;
        uint written = ParkCore.Hidden(deferred);
        uint fadeIn = written & ~ParkCore.kModel;
        deferred = fadeIn; written = ParkCore.Hidden(fadeIn);
        Check(written == 1 && deferred == 0, "FadeIn while parked: still hidden, restored visible");
        Check((ParkCore.Hidden(uint.MaxValue) & ParkCore.kModel) != 0, "Everything stays hidden");
    }

    static void PlaceFile()
    {
        List<ParkCore.Place> l = new List<ParkCore.Place>();
        ParkCore.Place a = new ParkCore.Place(); a.Sim = 123456789012345UL; a.Region = "R1-north"; a.Left = 4815000; a.Parked = true; l.Add(a);
        ParkCore.Place b = new ParkCore.Place(); b.Sim = 42; b.Region = "debug"; b.Left = 99; b.Parked = false; l.Add(b);
        string text = ParkCore.PlaceText("SunsetValley.world", "Slot 3", 7000000, l);
        Check(text.Split('\n').Length == 4 && text.EndsWith("\n"), "header + 2 lines + final newline");
        List<ParkCore.Place> r;
        Check(ParkCore.PlaceRead(text, "SunsetValley.world", "Slot 3", 7000000, out r) == null && r.Count == 2, "round trip reads");
        Check(r.Count == 2 && r[0].Sim == a.Sim && r[0].Region == "R1-north" && r[0].Left == 4815000 && r[0].Parked, "line 1 back");
        Check(r.Count == 2 && r[1].Sim == 42 && r[1].Region == "debug" && r[1].Left == 99 && !r[1].Parked, "line 2 back");
        Check(ParkCore.PlaceRead(text, "SunsetValley.world", "Slot 3", 7000001, out r) == "stale" && r.Count == 0, "another game clock: stale, nothing used");
        Check(ParkCore.PlaceRead(text, "Bridgeport.world", "Slot 3", 7000000, out r) == "world" && r.Count == 0, "another world: ignored");
        Check(ParkCore.PlaceRead(text.Replace("{\"v\":2,", "{\"v\":3,"), "SunsetValley.world", "Slot 3", 7000000, out r) == "version", "newer file version");
        Check(ParkCore.PlaceRead(text.Replace(",\"n\":2}", ",\"n\":3}"), "SunsetValley.world", "Slot 3", 7000000, out r) == "format" && r.Count == 0, "count mismatch (cut file)");
        Check(ParkCore.PlaceRead(text.Replace("\"park\":1", "\"park\":7"), "SunsetValley.world", "Slot 3", 7000000, out r) == "format", "bad park flag");
        Check(ParkCore.PlaceRead(text.Replace("\"sim\":\"42\"", "\"sim\":\"0\""), "SunsetValley.world", "Slot 3", 7000000, out r) == "format", "sim id 0");
        Check(ParkCore.PlaceRead(text, "SunsetValley.world", "Slot 4", 7000000, out r) == "save" && r.Count == 0, "another save of the same game: ignored");
        string k1 = ParkCore.PlaceKey(0x0123456789abcdefUL, "Slot 3"), k2 = ParkCore.PlaceKey(0x0123456789abcdefUL, "Slot 4");
        Check(k1.Length == 25 && k1.StartsWith("0123456789abcdef-") && k1 != k2 && k1 == ParkCore.PlaceKey(0x0123456789abcdefUL, "SLOT 3"), "key: guid, dash, 8 hex of the save id (case-blind) (" + k1 + ")");
        Check(ParkCore.PlaceKey(1, null) == ParkCore.PlaceKey(1, ""), "no save id: one key");
        Check(ParkCore.PlaceRead("", "SunsetValley.world", "Slot 3", 7000000, out r) == "format", "empty file");
        Check(ParkCore.PlaceRead(new string('x', ParkCore.kPlaceMaxBytes + 1), "w", "s", 0, out r) == "format", "oversized file");
        string empty = ParkCore.PlaceText("SunsetValley.world", "Slot 3", 5, new List<ParkCore.Place>());
        Check(ParkCore.PlaceRead(empty, "SunsetValley.world", "Slot 3", 5, out r) == null && r.Count == 0, "a save with nobody held: an empty, valid file");
        // names are cleaned so nothing needs escaping
        Check(ParkCore.Clean("a\"b\\c\nd") == "a_b_c_d", "quote, backslash, control cleaned");
        Check(ParkCore.Clean(new string('z', 200)).Length == 96, "long names cut at 96");
        ParkCore.Place q = new ParkCore.Place(); q.Sim = 7; q.Region = "we\"ird"; q.Left = 1; q.Parked = true;
        string t2 = ParkCore.PlaceText("My World \"x\".world", "Slot 3", 3, new List<ParkCore.Place>(new ParkCore.Place[] { q }));
        Check(ParkCore.PlaceRead(t2, "My World \"x\".world", "Slot 3", 3, out r) == null && r.Count == 1 && r[0].Region == "we_ird", "dirty world and region names round trip");
        Check(ParkCore.Field("{\"a\":-12,\"b\":\"x\"}", "a") == "-12" && ParkCore.Field("{\"a\":-12,\"b\":\"x\"}", "b") == "x" && ParkCore.Field("{\"a\":1}", "c") == null, "field reader");
        // the file never exceeds the native buffer: 64 lines of the longest names
        List<ParkCore.Place> big = new List<ParkCore.Place>();
        for (int i = 0; i < ParkCore.kPlaceMaxLines; i++) { ParkCore.Place p = new ParkCore.Place(); p.Sim = ulong.MaxValue; p.Region = new string('r', 200); p.Left = long.MaxValue; p.Parked = true; big.Add(p); }
        string bt = ParkCore.PlaceText(new string('w', 200), new string('s', 200), long.MaxValue, big);
        Check(bt.Length <= ParkCore.kPlaceMaxBytes, "64 lines with the longest names fit the native buffer (" + bt.Length + ")");
    }
}
