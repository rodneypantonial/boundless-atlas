// Boundless Atlas script half of the region store gate (docs/025 §6). Does nothing unless atlas.asi runs with
// [PagedLots] Oop=1: without it the internal calls below are not registered, the first one throws and this stays idle.
//
//   D6 report   at script load the code, pass or refusal (static constructor of Instantiator; before the native side
//               registered its calls it is retried, never with wait), and again at world load start with wait = 1: the
//               native side then holds the sim thread up to 10 s for its verdict and, on a pass at the first world
//               load of the process (D8: no world start or quit seen before), puts every held atlas.asi patch in on this
//               thread before the world loads; else Atlas
//               is off for the session.
//   Big world   stood down and the loaded world is larger than 4096 m (an Atlas-made world): a notice that it cannot run
//               without Atlas, and every save is refused (never "plays as without Atlas").
//   Notice      the stand-down and the host-loss sentence as an EA notification, once each per session, at world load
//               finished and from the probe's task.
//   Save gate   SaveBracket gate "oop", order 30 (after rings 10 and rebase 20): after a host loss a save to another file
//               than the loaded save (Save As, a first save) is refused with SaveBracket.kRefuseCode, because its page
//               copies cannot be verified (docs/025 §6.2 item 3). A save to the loaded file goes on. A travel save
//               cannot be refused: the bracket logs travel-unrefusable. Registered only with Oop=1 (OopState answers).
//
// D6 codes: 0 gate registered with both SaveBracket swaps live, 2 a swap refused (SaveBracket.Status() in the line).
// Household Sims: nothing here pages or changes any Sim; the store only carries pages of lots the probe chose.
using System;
using System.Runtime.CompilerServices;
using Sims3.SimIFace;
using Sims3.UI;

namespace Atlas
{
    public static partial class Native
    {
        // Registered by atlas.asi only with [PagedLots] Oop=1 (oop.cpp).
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void OopGate(int code, int wait);
        // low byte: 0 off, 1 gate, 2 armed, 3 stood down, 4 host lost; next byte: the failed check (1-7)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int OopState();
        // 0 = the save may run; 2 = refused (host lost and the save needs page copies)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int OopSaveOk(int needsPageCopies);
        // writes the store's summary line to atlas.log; returns OopState
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int OopStatus();
        // world quit: verify slots reset, the plugin's cache cleared
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void OopWorldQuit();
    }

    public static class Oop
    {
        static bool sGateAdded, sToldStoodDown, sToldLost, sBigWorldRefused;
        static string sGateWhy; // null = registered with both swaps live

        // wait: the world load start call (sim thread), the only one that may arm. A retry never waits: run late (in the
        // world, from the ready task) it would put the patches in under a loaded world (docs/052 §4.2).
        public static void Report(bool wait)
        {
            if (!AtlasNative.Decided("oop", AtlasNative.kOop, delegate { Report(false); }))
            {
                if (wait) AtlasNative.Say("atlas:oop world load start before the oop group was known: no verdict wait this world (the native gate decides at its own D6 / D8)");
                return; // not known yet (docs/031 §16.2): retried
            }
            if (!AtlasNative.Has(AtlasNative.kOop))
            {   // never call a missing internal call (AtlasNative.cs); Oop=1 without its calls: the gate refuses saves (G-686)
                if (!sGateAdded && AtlasNative.Wanted(AtlasNative.kOop)) { sGateAdded = true; sGateWhy = SaveBracket.RegisterGate("oop", 30, SaveGate); AtlasNative.Say("atlas:oop [PagedLots] Oop=1 but " + AtlasNative.Missing(AtlasNative.kOop) + ": saves refused this session"); }
                return;
            }
            try { Native.OopState(); }
            catch (Exception) { return; } // Oop=0, no asi, or the calls are not registered yet: nothing swapped
            if (!sGateAdded)
            {
                sGateAdded = true;
                sGateWhy = SaveBracket.RegisterGate("oop", 30, SaveGate);
                AtlasNative.Say("atlas:oop save gate oop order 30 " + (sGateWhy == null ? "live" : "NOT live: " + sGateWhy));
            }
            int code = sGateWhy == null ? 0 : 2;
            // Reported at script load (or its retry) too, pass or refusal: the gate is registered once, so the code is final,
            // and the native D6 decides without a world (docs/052 §4.2). Only the world load start call (wait 1) may arm.
            try { Native.OopGate(code, wait ? 1 : 0); }
            catch (Exception) { return; }
            AtlasNative.Say("atlas:oop script D6 " + (code == 0 ? "ok" : "code " + code + " (" + SaveBracket.Status() + ")") + (wait ? " at world load" : " at script load"));
        }

        // Same file as the loaded save (ids compared without case and the .sims3 ending), so no new page copies.
        static bool SameFile(LoadSaveFileInfo info)
        {
            if (info == null) return false;
            string target = info.ID, loaded = null;
            using (LoadSaveFileInfo cur = LoadSaveManager.GetCurrentSaveGameInfo()) if (cur != null) loaded = cur.ID;
            if (string.IsNullOrEmpty(target) || string.IsNullOrEmpty(loaded)) return false; // a first save: a new file
            return string.Compare(Strip(target), Strip(loaded), StringComparison.OrdinalIgnoreCase) == 0;
        }
        static string Strip(string id)
        {
            return id.EndsWith(".sims3", StringComparison.OrdinalIgnoreCase) ? id.Substring(0, id.Length - 6) : id;
        }

        // SaveBracket gate: 0 = allow, else SaveBracket.kRefuseCode. On a travel save the bracket logs travel-unrefusable.
        public static uint SaveGate(string kind, LoadSaveFileInfo info, bool travelling)
        {
            if (!AtlasNative.Has(AtlasNative.kOop)) return UnregisteredGate("oop", AtlasNative.kOop, "[PagedLots] Oop", kind); // never call a missing internal call (icall-guard-check)
            bool travel = kind == "travel-save";
            if (sBigWorldRefused)
            {
                if (!travel) Show("Boundless Atlas: this world is larger than 4096 m and Atlas is off this session. Saving is refused so the save is not damaged. Quit without saving and fix the Atlas install (atlas.log).");
                AtlasNative.Say("atlas:oop save refused (" + kind + "): world over 4096 m with Atlas stood down");
                return SaveBracket.kRefuseCode;
            }
            bool same = !travel && SameFile(info);
            int r;
            try { r = Native.OopSaveOk(same ? 0 : 1); }
            catch (Exception e) { AtlasNative.Say("atlas:oop save refused (" + kind + "): the save check threw " + e.GetType().Name); return SaveBracket.kRefuseCode; }   // F9 (G-635): no answer is no yes
            if (r == 0) return 0;
            if (!travel) Show("Boundless Atlas: region streaming stopped this session, so a save to a new file cannot copy its region pages. Save under the current name, then restart the game.");
            AtlasNative.Say("atlas:oop save refused (" + kind + ", " + (travel ? "travel" : "new file " + (info != null ? info.ID : "?")) + "): host lost");
            return SaveBracket.kRefuseCode;
        }

        public static void WorldQuit()
        {
            if (AtlasNative.Has(AtlasNative.kOop)) { try { Native.OopWorldQuit(); } catch (Exception) { } }
        }

        // Once per session each: the stand-down and the host-loss notice.
        public static void NoticeIfNeeded()
        {
            int s;
            if (!AtlasNative.Has(AtlasNative.kOop)) return;
            try { s = Native.OopState(); } catch (Exception) { return; }
            int state = s & 0xFF, check = s >> 8;
            if (state == 3 && !sToldStoodDown)
            {
                sToldStoodDown = true;
                float w = 0, h = 0;
                try { Rect r = World.GetTerrainExtents(); w = r.Width; h = r.Height; } catch (Exception) { }
                if (w > 4096f || h > 4096f)
                {
                    // An Atlas-made world without Atlas: never "plays as without Atlas"; saving is refused (SaveGate).
                    sBigWorldRefused = true;
                    AtlasNative.Say("atlas:oop world " + w + " x " + h + " m with Atlas stood down at D" + check + ": refused (saves refused, notice shown)");
                    Show("Boundless Atlas is off this session: dependency check D" + check + " failed (" + CheckText(check) + "). This world (" + (int)w + " x " + (int)h + " m) was made with Atlas and cannot run without it. Saving is refused" + (sGateAdded && sGateWhy == null ? "" : " only where possible: do not save") + ". Quit without saving and fix the Atlas install. Details: atlas.log next to atlas.asi.");
                }
                else
                    Show("Boundless Atlas is off this session: dependency check D" + check + " failed (" + CheckText(check) + "). This world is not larger than 4096 m and plays as without Atlas. Details: atlas.log next to atlas.asi.");
            }
            if (state == 4 && !sToldLost)
            {
                sToldLost = true;
                Show("Boundless Atlas: the Apex restart host ended, region streaming stopped. Far lots stay as they are; Save As is refused. Save under the current name and restart the game.");
            }
        }

        static string CheckText(int check)
        {
            switch (check)
            {
                case 1: return "Apex Radiance with the plugin host";
                case 2: return "the Apex restart host";
                case 3: return "atlas-oop.dll in Apex's plugin list";
                case 4: return "matching atlas.asi and atlas-oop.dll";
                case 5: return "sims3-modernization's ts3native";
                case 6: return "Atlas's save bracket (SaveGame and SaveTravel swaps)";
                case 7: return "the Apex helper channel";
                case 8: return "no world in memory before the Atlas patches";
                default: return "unknown";
            }
        }

        // G-686: a save gate whose group is not registered. Switch off: vanilla, the save is allowed. Switch on (registration
        // failed): refused with one log line and one notice a session, since the save would lack the state the switch promised.
        static bool sToldUnregistered;
        internal static uint UnregisteredGate(string who, int group, string sw, string kind)
        {
            if (!GuardCore.SaveRefused(AtlasNative.Has(group), AtlasNative.Wanted(group))) return 0;
            AtlasNative.Say("atlas:" + who + " save refused (" + kind + "): " + sw + "=1 but " + AtlasNative.Missing(group));
            if (kind != "travel-save" && !sToldUnregistered)
            {
                sToldUnregistered = true;
                Show("Boundless Atlas: " + sw + " is on but its part of atlas.asi is not loaded this session. Saving is refused so the save is not damaged. Quit without saving and check atlas.log.");
            }
            return SaveBracket.kRefuseCode;
        }

        static void Show(string text)
        {
            try { StyledNotification.Show(new StyledNotification.Format(text, StyledNotification.NotificationStyle.kSystemMessage)); }
            catch (Exception) { }
        }
    }
}
