// Pure parts of the frozen park (Park.cs) and of the RG-3 placement file, with no game type in them so the offline
// self-check (tools/selftest/park) compiles them alone: the refusal order, the safe point, the hidden-flag defer rule,
// the placement file format and its stale test.
using System;
using System.Collections.Generic;
using System.Text;

namespace Atlas
{
    public static class ParkCore
    {
        public const uint kModel = 1;  // EA's HiddenFlags.Model (SimIFace HiddenFlags: Nothing 0, Model 1, Footprint 2, Darklot 4)

        // Why a Sim may not be parked, or null. Fixed order: the first reason wins, so the log and the harness read one
        // word. Unknown scope (no description, no household, a Sim object that is not the description's) is never parked.
        // F6 (G-633): household Sims are never parked either (household = Scope.HouseholdExempt: active household,
        // selectable, selected, unknown); the park acts on Sims the player does not control only. HouseholdToo never lifts it.
        public static string Refuse(bool on, bool known, bool household, bool selected, bool parked, bool pending, bool inWorld, bool hiddenAlready)
        {
            if (!on) return "off";
            if (!known) return "unknown-scope";
            if (selected) return "selected";
            if (household) return "household";
            if (parked) return "already-parked";
            if (pending) return "already-pending";
            if (!inWorld) return "not-in-world";
            if (hiddenAlready) return "hidden-already";
            return null;
        }

        // The park is applied only with an empty queue, no running interaction, no route and the standing posture: then
        // nothing of the Sim is mid-way and the release finds it as it was (no interaction to resume, no route to finish).
        public static bool Safe(int queueCount, bool hasCurrent, bool routing, bool standing)
        {
            return queueCount == 0 && !hasCurrent && !routing && standing;
        }

        // Hidden flags while parked: the object always has Model set; what EA writes meanwhile becomes the value restored at
        // unpark (the last writer wins, as it would have without the park).
        public static uint Hidden(uint wanted) { return wanted | kModel; }

        // ---- RG-3 placement file (docs/022 §6.3 step 3): Sim id, region, leave time; no Sim data ----

        public const int kPlaceVersion = 3;  // 2: the save id in the header and in the file key; 3: travel-save damage fields
        public const int kPlaceMaxLines = 64;
        public const int kPlaceMaxBytes = 32768;

        // Left = game ticks when the Sim was left behind (parked) or its hold began (plain hold); Parked = park it again.
        // Dmg = travel-save damage codes (Damage below), "" when none; then H0/P0/F0/A0 are the vanilla values the load
        // repair needs (hidden flags, pie menu off, footprint on, autonomy disabled count; decay values ride in the codes).
        public sealed class Place { public ulong Sim; public string Region; public long Left; public bool Parked; public string Dmg = ""; public uint H0; public bool P0, F0; public int A0; }

        // ---- travel-save damage (docs/042 §13): a travel save cannot be refused, so what the forced restore could not
        // write back is named here, kept as a save guard and repaired at the next load ----

        // What still differs from the recorded vanilla values after the forced restore: space-separated codes in a fixed
        // order (hidden pie footprint autonomy decay.<motive>.<vanilla 0|1>), "" when everything matches.
        public static string Damage(uint h0, uint h, bool p0, bool p, bool hasFoot, bool f0, bool f, int a0, int a, IDictionary<int, bool> d0, IDictionary<int, bool> d)
        {
            List<string> c = new List<string>();
            if (h != h0) c.Add("hidden");
            if (p != p0) c.Add("pie");
            if (hasFoot && f != f0) c.Add("footprint");
            if (a != a0) c.Add("autonomy");
            List<int> keys = new List<int>(d0.Keys); keys.Sort();
            foreach (int k in keys) { bool v; if (d.TryGetValue(k, out v) && v != d0[k]) c.Add("decay." + k + "." + (d0[k] ? 1 : 0)); }
            return string.Join(" ", c.ToArray());
        }

        public const int kDmgMax = 256;  // the codes in a place line; 64 such lines still fit kPlaceMaxBytes

        public static bool HasCode(string dmg, string code) { return (" " + (dmg ?? "") + " ").IndexOf(" " + code + " ", StringComparison.Ordinal) >= 0; }

        // the decay codes as motive -> vanilla value
        public static Dictionary<int, bool> DecayCodes(string dmg)
        {
            Dictionary<int, bool> r = new Dictionary<int, bool>();
            foreach (string c in (dmg ?? "").Split(' '))
            {
                string[] x = c.Split('.'); int k;
                if (x.Length == 3 && x[0] == "decay" && int.TryParse(x[1], out k) && (x[2] == "0" || x[2] == "1")) r[k] = x[2] == "1";
            }
            return r;
        }

        // Load repair undoes only the park's own direction, never a value EA could have set itself: the bits the park
        // added to the hidden flags, pie menu off, footprint off, the autonomy steps above the vanilla count, decay off.
        public static uint HiddenRepair(uint live, uint h0) { return live & ~(Hidden(h0) & ~h0); }
        public static int AutRepairSteps(int live, int a0) { return live > a0 && a0 >= 0 ? live - a0 : 0; }

        // the codes of dmg that still show the park's direction in the live values: "" when the repair is complete
        public static string RepairLeft(string dmg, uint h, uint h0, bool p, bool p0, bool hasFoot, bool f, bool f0, int a, int a0, IDictionary<int, bool> decayLive)
        {
            List<string> c = new List<string>();
            if (HasCode(dmg, "hidden") && HiddenRepair(h, h0) != h) c.Add("hidden");
            if (HasCode(dmg, "pie") && p && !p0) c.Add("pie");
            if (HasCode(dmg, "footprint") && hasFoot && f0 && !f) c.Add("footprint");
            if (HasCode(dmg, "autonomy") && AutRepairSteps(a, a0) > 0) c.Add("autonomy");
            foreach (KeyValuePair<int, bool> e in DecayCodes(dmg)) { bool v; if (e.Value && decayLive.TryGetValue(e.Key, out v) && !v) c.Add("decay." + e.Key + ".1"); }
            return string.Join(" ", c.ToArray());
        }

        // File key: the game guid (16 hex) and the FNV-1a 32 of the save id (EA's LoadSaveFileInfo.ID, the save-as name at a
        // save), so two saves of one game never share a file (as the born-paged sidecar keys by both)
        public static string PlaceKey(ulong gameGuid, string saveId)
        {
            uint h = 2166136261;
            foreach (char c in (saveId ?? "").ToLowerInvariant()) { h ^= c; h *= 16777619; }
            return gameGuid.ToString("x16") + "-" + h.ToString("x8");
        }

        // printable ASCII without quote and backslash, at most max characters (96 unless given): nothing in the file needs escaping
        public static string Clean(string s) { return Clean(s, 96); }
        public static string Clean(string s, int max)
        {
            if (s == null) return "";
            StringBuilder b = new StringBuilder();
            foreach (char c in s) { if (b.Length == max) break; b.Append(c >= 0x20 && c < 0x7F && c != '"' && c != '\\' ? c : '_'); }
            return b.ToString();
        }

        // header line (world file, save id and the game clock at the save), then one line per held Sim
        public static string PlaceText(string world, string save, long ticks, List<Place> lines)
        {
            StringBuilder b = new StringBuilder();
            b.Append("{\"v\":").Append(kPlaceVersion).Append(",\"kind\":\"head\",\"world\":\"").Append(Clean(world)).Append("\",\"save\":\"").Append(Clean(save)).Append("\",\"ticks\":").Append(ticks)
             .Append(",\"n\":").Append(lines.Count).Append("}\n");
            foreach (Place p in lines)
                b.Append("{\"v\":").Append(kPlaceVersion).Append(",\"sim\":\"").Append(p.Sim).Append("\",\"region\":\"").Append(Clean(p.Region))
                 .Append("\",\"left\":").Append(p.Left).Append(",\"park\":").Append(p.Parked ? 1 : 0)
                 .Append(string.IsNullOrEmpty(p.Dmg) ? "" : ",\"dmg\":\"" + Clean(p.Dmg, kDmgMax) + "\",\"h0\":" + p.H0 + ",\"p0\":" + (p.P0 ? 1 : 0) + ",\"f0\":" + (p.F0 ? 1 : 0) + ",\"a0\":" + p.A0).Append("}\n");
            return b.ToString();
        }

        // Reads a placement file. Returns null and the lines when it belongs to this load (same world, same game clock as
        // the save that wrote it), else why not: "stale" (a later save without the mod, or an older save of the same game),
        // "world", "save" (another save id), "version", "format". A file that does not belong is ignored, never repaired.
        public static string PlaceRead(string text, string world, string save, long ticks, out List<Place> lines)
        {
            lines = new List<Place>();
            if (text == null || text.Length > kPlaceMaxBytes) return "format";
            string[] rows = text.Split('\n');
            if (rows.Length < 1 || rows[0].Length == 0) return "format";
            string v = Field(rows[0], "v"), kind = Field(rows[0], "kind"), w = Field(rows[0], "world"), t = Field(rows[0], "ticks"), n = Field(rows[0], "n"), sv = Field(rows[0], "save");
            int ver, count; long tk;
            if (v == null || !int.TryParse(v, out ver)) return "format";
            if (ver != kPlaceVersion) return "version";
            if (kind != "head" || w == null || sv == null || t == null || n == null || !long.TryParse(t, out tk) || !int.TryParse(n, out count) || count < 0 || count > kPlaceMaxLines) return "format";
            if (w != Clean(world)) return "world";
            if (sv != Clean(save)) return "save";
            if (tk != ticks) return "stale";
            for (int i = 1; i < rows.Length; i++)
            {
                if (rows[i].Length == 0) continue;
                string s = Field(rows[i], "sim"), r = Field(rows[i], "region"), l = Field(rows[i], "left"), k = Field(rows[i], "park");
                Place p = new Place();
                if (s == null || r == null || l == null || (k != "0" && k != "1") || !ulong.TryParse(s, out p.Sim) || !long.TryParse(l, out p.Left) || p.Sim == 0) { lines.Clear(); return "format"; }
                p.Region = r; p.Parked = k == "1";
                string dm = Field(rows[i], "dmg");
                if (dm != null && dm.Length > 0)
                {
                    string h0 = Field(rows[i], "h0"), p0 = Field(rows[i], "p0"), f0 = Field(rows[i], "f0"), a0 = Field(rows[i], "a0");
                    if (h0 == null || !uint.TryParse(h0, out p.H0) || (p0 != "0" && p0 != "1") || (f0 != "0" && f0 != "1") || a0 == null || !int.TryParse(a0, out p.A0) || p.A0 < 0) { lines.Clear(); return "format"; }
                    p.Dmg = dm; p.P0 = p0 == "1"; p.F0 = f0 == "1";
                }
                lines.Add(p);
            }
            if (lines.Count != count) { lines.Clear(); return "format"; }
            return null;
        }

        // value of "key": a quoted string (no escapes, PlaceText never writes one) or a bare number; null when missing
        public static string Field(string row, string key)
        {
            string k = "\"" + key + "\":";
            int i = row.IndexOf(k, StringComparison.Ordinal);
            if (i < 0) return null;
            i += k.Length;
            if (i < row.Length && row[i] == '"')
            {
                int e = row.IndexOf('"', i + 1);
                return e < 0 ? null : row.Substring(i + 1, e - i - 1);
            }
            int j = i;
            while (j < row.Length && (char.IsDigit(row[j]) || row[j] == '-')) j++;
            return j == i ? null : row.Substring(i, j - i);
        }
    }
}
