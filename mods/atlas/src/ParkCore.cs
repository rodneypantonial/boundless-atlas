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
        public static string Refuse(bool on, bool known, bool activeHousehold, bool selected, bool parked, bool pending, bool inWorld, bool hiddenAlready)
        {
            if (!on) return "off";
            if (!known) return "unknown-scope";
            if (!activeHousehold) return "not-active-household";
            if (selected) return "selected";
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

        public const int kPlaceVersion = 2;  // 2: the save id in the header and in the file key
        public const int kPlaceMaxLines = 64;
        public const int kPlaceMaxBytes = 16384;

        // Left = game ticks when the Sim was left behind (parked) or its hold began (plain hold); Parked = park it again
        public sealed class Place { public ulong Sim; public string Region; public long Left; public bool Parked; }

        // File key: the game guid (16 hex) and the FNV-1a 32 of the save id (EA's LoadSaveFileInfo.ID, the save-as name at a
        // save), so two saves of one game never share a file (as the born-paged sidecar keys by both)
        public static string PlaceKey(ulong gameGuid, string saveId)
        {
            uint h = 2166136261;
            foreach (char c in (saveId ?? "").ToLowerInvariant()) { h ^= c; h *= 16777619; }
            return gameGuid.ToString("x16") + "-" + h.ToString("x8");
        }

        // printable ASCII without quote and backslash, at most 96 characters: nothing in the file needs escaping
        public static string Clean(string s)
        {
            if (s == null) return "";
            StringBuilder b = new StringBuilder();
            foreach (char c in s) { if (b.Length == 96) break; b.Append(c >= 0x20 && c < 0x7F && c != '"' && c != '\\' ? c : '_'); }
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
                 .Append("\",\"left\":").Append(p.Left).Append(",\"park\":").Append(p.Parked ? 1 : 0).Append("}\n");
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
