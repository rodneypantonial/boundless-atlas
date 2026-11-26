// One shared bracket around Sims3.SimIFace.LoadSaveManager.SaveGame and SaveTravel, the static forwarders every save
// path calls before the native save (menu, autosave, GameStates travel saves, NRaas Saver and Traveler). Atlas
// features never swap those two methods themselves: two swaps of one method break each other. They register ordered
// gates and Pre / Post handlers here; the first Register or RegisterGate swaps both methods once (FreezeSwap.Patch, the
// ts3fixes mechanism), so nothing is swapped while every feature that needs it is off.
//
// v2 (docs/031 §11): gates. Every gate runs, by ascending order, before any Pre handler. A gate returns 0 to allow or
// an error code to refuse. On a normal save ("save", SaveGame) the first nonzero code is returned as EA's result: no
// Pre handler, no EA body, no Post handler, the file on disk untouched. The only EA caller, OptionsModel.SaveGame
// (Sims3GameplaySystems), then shows its "save failed, error code" dialog (default case of its eLoadSaveErrorCode
// switch; codes 6, 7 and 8 get other texts), skips GameStates.LoadFileName and the save metadata, and returns false
// [verified, static, decompiled OptionsModel.SaveGame]. Use kRefuseCode (4281420, never one of EA's codes 0..17).
// A travel save ("travel-save", SaveTravel; GameStates ignores its result) cannot be refused: a nonzero gate is logged
// as travel-unrefusable and the save goes on. The gate owner shows the player notification for its own refusal.
//
// Order: Pre handlers run by ascending order before EA's body, Post handlers by descending order after it (also when
// EA's body throws). A Pre that throws is logged and its Post is skipped; the save goes on. A gate that throws is
// logged and counts as allow. Orders in use: gates 5 park (docs/042: refuses a save a parked Sim cannot be undone for),
// 10 rings save guard, 20 rebase, 30 oop, 35 born (docs/036), 40 seed (docs/048 §4: evict pending or a household Sim
// outside the world, only with [Regions] SeedSave=1); handlers 10 loader A (drain parked proxies,
// docs/023 §9.10.1), 15 park (docs/042: unpark before freeze releases its holds, park again after freeze held them
// again, then the RG-3 placement file after a kNoError save), 20 freeze (release holds before, re-hold after), 30 rebase
// (docs/022 §8.8.12: window sidecar after the save, Post only), 35 born
// (docs/036: skipped-lot manifest, temp in Pre, commit in Post), 40 seed (seed sidecar after a kNoError save,
// docs/361 §6.6, its Post runs first, right after EA's body; with SeedSave=1 also a Pre: transient generated households
// promoted, relationship audit, docs/048 §4).
// Offline self-check: node tools/selftest/savebracket/run.ts.
using System;
using System.Collections.Generic;
using Sims3.SimIFace;

namespace Atlas
{
    public static class SaveBracket
    {
        public const uint kRefuseCode = 4281420; // 'ATL', the rings save guard's code

        // kind: "save" (SaveGame) or "travel-save" (SaveTravel); the token goes to the same handler's Post
        public delegate object PreHandler(string kind, bool travelling);
        public delegate void PostHandler(object token, string kind, uint result);
        // info is null for "travel-save"; 0 = allow, else the error code EA's caller gets
        public delegate uint GateHandler(string kind, LoadSaveFileInfo info, bool travelling);

        sealed class Entry { public string Name; public int Order; public PreHandler Pre; public PostHandler Post; public GateHandler Gate; }
        static readonly List<Entry> sEntries = new List<Entry>(), sGates = new List<Entry>();
        static string sSaveGame, sSaveTravel; // null = not tried, "ok", else why the swap was refused
        static int sRefused, sTravelUnrefusable, sGateErrors;

        // Adds a handler pair (once per name) and swaps the two methods on the first call. Returns null when both swaps
        // are in, else why not (the handlers then never run).
        public static string Register(string name, int order, PreHandler pre, PostHandler post)
        {
            Entry n = new Entry(); n.Name = name; n.Order = order; n.Pre = pre; n.Post = post;
            return Add(sEntries, n, "handler");
        }

        // Adds a gate (once per name), asked before every save; swaps the two methods on the first call like Register.
        public static string RegisterGate(string name, int order, GateHandler gate)
        {
            Entry n = new Entry(); n.Name = name; n.Order = order; n.Gate = gate;
            return Add(sGates, n, "gate");
        }

        static string Add(List<Entry> list, Entry n, string what)
        {
            foreach (Entry e in list) if (e.Name == n.Name) return SwapError();
            int i = 0;
            while (i < list.Count && list[i].Order <= n.Order) i++;
            list.Insert(i, n);
            if (sSaveGame == null)
            {
                sSaveGame = FreezeSwap.Patch(typeof(LoadSaveManager), "SaveGame", new Type[] { typeof(LoadSaveFileInfo), typeof(bool) }, typeof(SaveBracket), "SaveHook", "SaveOrig") ?? "ok";
                sSaveTravel = FreezeSwap.Patch(typeof(LoadSaveManager), "SaveTravel", Type.EmptyTypes, typeof(SaveBracket), "TravelHook", "TravelOrig") ?? "ok";
                AtlasNative.Say("atlas:save bracket SaveGame " + sSaveGame + ", SaveTravel " + sSaveTravel);
            }
            AtlasNative.Say("atlas:save bracket " + what + " " + n.Name + " order " + n.Order + (SwapError() == null ? "" : " (not active: " + SwapError() + ")"));
            return SwapError();
        }

        static string SwapError()
        {
            return sSaveGame == "ok" && sSaveTravel == "ok" ? null : "SaveGame " + (sSaveGame ?? "not tried") + ", SaveTravel " + (sSaveTravel ?? "not tried");
        }

        // Both swaps, the gates and handlers in run order, and the gate counters. For the harness and the log.
        public static string Status()
        {
            string s = "SaveGame " + (sSaveGame ?? "not tried") + ", SaveTravel " + (sSaveTravel ?? "not tried") + "; gates";
            foreach (Entry e in sGates) s += " " + e.Name + "(" + e.Order + ")";
            s += "; handlers";
            foreach (Entry e in sEntries) s += " " + e.Name + "(" + e.Order + ")";
            return s + "; refused " + sRefused + ", travel-unrefusable " + sTravelUnrefusable + ", gate errors " + sGateErrors;
        }

        // First nonzero gate code, or 0. Every gate runs on a travel save (each may log), none can refuse it.
        static uint Gates(string kind, LoadSaveFileInfo info, bool travelling)
        {
            bool travel = kind == "travel-save";
            foreach (Entry e in sGates)
            {
                uint code;
                try { code = e.Gate(kind, info, travelling); }
                catch (Exception x) { sGateErrors++; AtlasNative.Say("atlas:save bracket-error gate " + e.Name + " " + kind + ": " + x.GetType().Name + " (allowed)"); continue; }
                if (code == 0) continue;
                if (travel) { sTravelUnrefusable++; AtlasNative.Say("atlas:save travel-unrefusable gate=" + e.Name + " code=" + code + ": saved anyway"); continue; }
                sRefused++;
                AtlasNative.Say("atlas:save gate-refused gate=" + e.Name + " kind=" + kind + " code=" + code + " (no handler, no EA save; EA's save-failed dialog)");
                return code;
            }
            return 0;
        }

        static object[] Before(string kind, bool travelling)
        {
            object[] tokens = new object[sEntries.Count];
            for (int i = 0; i < sEntries.Count; i++)
            {
                try { tokens[i] = sEntries[i].Pre != null ? sEntries[i].Pre(kind, travelling) : null; }
                catch (Exception e) { tokens[i] = sSkip; AtlasNative.Say("atlas:save bracket-error handler " + sEntries[i].Name + " pre " + kind + ": " + e.GetType().Name); }
            }
            return tokens;
        }

        static void After(object[] tokens, string kind, uint result)
        {
            for (int i = tokens.Length - 1; i >= 0; i--)
            {
                if (tokens[i] == sSkip || sEntries[i].Post == null) continue;
                try { sEntries[i].Post(tokens[i], kind, result); }
                catch (Exception e) { AtlasNative.Say("atlas:save bracket-error handler " + sEntries[i].Name + " post " + kind + ": " + e.GetType().Name); }
            }
        }

        static readonly object sSkip = new object();

        public static uint SaveHook(LoadSaveFileInfo info, bool travelling)
        {
            uint refused = Gates("save", info, travelling);
            if (refused != 0) return refused;
            object[] t = Before("save", travelling);
            uint r = 14;
            try { r = SaveOrig(info, travelling); }
            finally { After(t, "save", r); }
            return r;
        }
        public static uint SaveOrig(LoadSaveFileInfo info, bool travelling) { return 14; } // stub: receives EA's body

        public static uint TravelHook()
        {
            Gates("travel-save", null, true);
            object[] t = Before("travel-save", true);
            uint r = 14;
            try { r = TravelOrig(); }
            finally { After(t, "travel-save", r); }
            return r;
        }
        public static uint TravelOrig() { return 14; } // stub: receives EA's body
    }
}
