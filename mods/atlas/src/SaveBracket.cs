// One shared bracket around Sims3.SimIFace.LoadSaveManager.SaveGame and SaveTravel, the static forwarders every save
// path calls before the native save (menu, autosave, GameStates travel saves, NRaas Saver and Traveler). Atlas
// features never swap those two methods themselves: two swaps of one method break each other. They register ordered
// Pre / Post handlers here; the first Register swaps both methods once (FreezeSwap.Patch, the ts3fixes mechanism), so
// nothing is swapped while every feature that needs it is off.
//
// Order: Pre handlers run by ascending order before EA's body, Post handlers by descending order after it (also when
// EA's body throws). A Pre that throws is logged and its Post is skipped; the save goes on. Orders in use: 10 loader A
// (drain parked proxies, docs/023 §9.10.1), 20 freeze (release holds before, re-hold after).
// This file is carried identically by every branch that uses it (feature/loader-a-1126, feature/frozen-sim-1126).
using System;
using System.Collections.Generic;
using Sims3.SimIFace;

namespace Atlas
{
    public static class SaveBracket
    {
        // kind: "save" (SaveGame) or "travel-save" (SaveTravel); the token goes to the same handler's Post
        public delegate object PreHandler(string kind, bool travelling);
        public delegate void PostHandler(object token, string kind, uint result);

        sealed class Entry { public string Name; public int Order; public PreHandler Pre; public PostHandler Post; }
        static readonly List<Entry> sEntries = new List<Entry>();
        static string sSaveGame, sSaveTravel; // null = not tried, "ok", else why the swap was refused

        // Adds a handler pair (once per name) and swaps the two methods on the first call. Returns null when both swaps
        // are in, else why not (the handlers then never run).
        public static string Register(string name, int order, PreHandler pre, PostHandler post)
        {
            foreach (Entry e in sEntries) if (e.Name == name) return Status();
            int i = 0;
            while (i < sEntries.Count && sEntries[i].Order <= order) i++;
            Entry n = new Entry(); n.Name = name; n.Order = order; n.Pre = pre; n.Post = post;
            sEntries.Insert(i, n);
            if (sSaveGame == null)
            {
                sSaveGame = FreezeSwap.Patch(typeof(LoadSaveManager), "SaveGame", new Type[] { typeof(LoadSaveFileInfo), typeof(bool) }, typeof(SaveBracket), "SaveHook", "SaveOrig") ?? "ok";
                sSaveTravel = FreezeSwap.Patch(typeof(LoadSaveManager), "SaveTravel", Type.EmptyTypes, typeof(SaveBracket), "TravelHook", "TravelOrig") ?? "ok";
                PagedLots.Say("atlas:save bracket SaveGame " + sSaveGame + ", SaveTravel " + sSaveTravel);
            }
            PagedLots.Say("atlas:save bracket handler " + name + " order " + order + (Status() == null ? "" : " (not active: " + Status() + ")"));
            return Status();
        }

        static string Status()
        {
            return sSaveGame == "ok" && sSaveTravel == "ok" ? null : "SaveGame " + (sSaveGame ?? "not tried") + ", SaveTravel " + (sSaveTravel ?? "not tried");
        }

        static object[] Before(string kind, bool travelling)
        {
            object[] tokens = new object[sEntries.Count];
            for (int i = 0; i < sEntries.Count; i++)
            {
                try { tokens[i] = sEntries[i].Pre != null ? sEntries[i].Pre(kind, travelling) : null; }
                catch (Exception e) { tokens[i] = sSkip; PagedLots.Say("atlas:save bracket-error handler " + sEntries[i].Name + " pre " + kind + ": " + e.GetType().Name); }
            }
            return tokens;
        }

        static void After(object[] tokens, string kind, uint result)
        {
            for (int i = tokens.Length - 1; i >= 0; i--)
            {
                if (tokens[i] == sSkip || sEntries[i].Post == null) continue;
                try { sEntries[i].Post(tokens[i], kind, result); }
                catch (Exception e) { PagedLots.Say("atlas:save bracket-error handler " + sEntries[i].Name + " post " + kind + ": " + e.GetType().Name); }
            }
        }

        static readonly object sSkip = new object();

        public static uint SaveHook(LoadSaveFileInfo info, bool travelling)
        {
            object[] t = Before("save", travelling);
            uint r = 14;
            try { r = SaveOrig(info, travelling); }
            finally { After(t, "save", r); }
            return r;
        }
        public static uint SaveOrig(LoadSaveFileInfo info, bool travelling) { return 14; } // stub: receives EA's body

        public static uint TravelHook()
        {
            object[] t = Before("travel-save", true);
            uint r = 14;
            try { r = TravelOrig(); }
            finally { After(t, "travel-save", r); }
            return r;
        }
        public static uint TravelOrig() { return 14; } // stub: receives EA's body
    }
}
