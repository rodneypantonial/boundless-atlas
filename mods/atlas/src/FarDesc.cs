// Far description store, game half (docs/045 §3, packages MH-0..MH-9; pure parts in FarDescCore.cs, native half in
// native/atlas/fardesc.cpp). Behind atlas.ini [FarDesc] Enable (default 0: no internal call, nothing swapped).
//
//   Enable=2 shadow   MH-0 census line and MH-2 related set R, far groups and pin reasons, once per sim hour; no hook,
//                     nothing moves out. The D0 commands (D0Step, D0Pairs) run here too. A save with stored groups loads
//                     every group back (the way to turn the store off: one session at 2, save, then 0). At Enable=0
//                     nothing is read: stored groups stay unreachable until 1, 2 or 3 again.
//   Enable=3 test     the by-id hooks go in; a group moves only on a harness command (TestEvict, TestMaterialise). The
//                     class (b) no-gaps gate and the dependency gate are waived and logged as TEST. Test worlds only.
//   Enable=1 on       as 3, plus automatic eviction of far groups (MovesPerTick per tick at most). Stands down (logged
//                     reason, nothing moves) unless: [PagedLots] Oop armed, NRaas StoryProgression absent (MH-9), every
//                     hook in, every class (b) pick site of docs/data/mh1-enumerators.csv hooked (no gaps, MH-6).
//
// Moves (MH-4): a far group (households with no edge to R; FarDescCore.Graph) is exported with EA's own household
// export (DownloadContent.ExportManagedContent over Household.ExportContent, plus the pairs between its households),
// with a fidelity census stored in the record (compared after the import at materialise: mhFidelityFail, an ERROR line),
// written to the store and read back byte for byte, and only then removed as EA's
// emigration removes a household (Remove, Dispose with EA's own events and EA's AddMiniSim: every stored Sim keeps a
// current mini that reads Instantiated, so cross-world and travel code sees it; MiniSimDescription.Find is swapped
// too, and a stored Sim whose mini EA dropped loads back). Any failed step before the removal leaves the game untouched
// (rollback = drop the record); a fault during the removal marks the store damaged and it stands down.
// Materialise: the record is read back, CRC checked, imported with EA's travel-import id rule (ids kept), household
// ids restored, the closed forms applied (MH-7: aging days, pair decay), added to the household list in one step.
// Moves run on the sim thread only, between ticks (the evictor task) or inside a by-id lookup (synchronous, no
// yield), never while paused, in CAS, build, menus, travel, a load or a save (FarDescCore.MoveGate). A lookup that
// hits a far Sim while paused, in CAS, build or mid-save loads it inline (FarDescCore.LookupGate; mhFindGated counts
// those inline loads): it only restores EA's own object, no sim time passes. Moving out stays gated.
//
// Household rule: household Sims, the selected Sim and unknown-scope Sims (no active household known: everything is
// resident) are never far; nor anyone related to them, anyone with a Sim object, a home lot in the world, a shared
// inventory, a role, special households (service, tourist, pet, alien, mermaid, servo, previous traveller, travel,
// descendants). [Experimental] HouseholdToo never applies.
// Saves (MH-8): nothing of the store goes into the .sims3. Before EA writes it (SaveBracket gate, order 40) the native
// half copies work\ to save\; a failed copy refuses the save and every group loads back. Materialised groups stay in
// work\ until the next load, where resident wins (and between two records the newer stamp), so a save that fails after
// the copy loses nothing. Save As: Post (order 50) copies the store to the new game guid. At world load work\ = save\.
// Stood down (self-check, hooks, NRaas StoryProgression found later, a failed commit, damage): stored groups load back
// one per tick, nothing moves out. Household list changes keep List._version (QuietList), so an EA walk over it
// does not throw; RelGuard does the same for the relationship dictionaries, and the holder scan (FarDescHolders.cs)
// pins descriptions held outside R's roots (mhEvictLeft is the check after the fact). All 64 class (b) sites are
// covered (FarDescSites*.cs: 35 proven by the pin rules, 29 swapped), so Enable=1 arms when every swap goes in; it
// stays default 0 until a game soak shows mhEvictLeft 0. Leaks: every index is dropped at quit.
// Log (atlas.log, tag atlas:fd): start line, stand-down line with reason, one line per move, refusal (reason code),
// fault; per-item lines only with Verbose=1 (first 5 per kind). State() and Census() for the harness.
using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using Sims3.Gameplay;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.ActorSystems;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Careers;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Objects;
using Sims3.Gameplay.Socializing;
using Sims3.Gameplay.Utilities;
using Sims3.SimIFace;
using Sims3.SimIFace.CAS;
using Sims3.SimIFace.CustomContent;

namespace Atlas
{
    // Registered by atlas.asi (fardesc.cpp) only with [FarDesc] Enable=1, 2 or 3.
    public static class FarDescNative
    {
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Switch(string name);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Log(string line);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Put(string key, ulong group, byte[] data, int length);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int GetLen(string key, ulong group);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int GetCopy(byte[] dst);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Drop(string key, ulong group);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Scan(string key);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern ulong ScanId(int i);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Bytes(string key);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Commit(string fromKey, string toKey);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Begin(string key);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Clean();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int FacetLoad(string key, ulong group);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern ulong FacetWord(int i, int w);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Quit();  // world quit: host copy and kept ops dropped; ops dropped
    }

    public static class FarDesc
    {
        public const string kVersion = FarDescCore.kVersion;
        const BindingFlags kInst = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;
        const BindingFlags kStat = BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;
        const uint kChildCount = 0x46440001u, kPairCount = 0x46440002u, kPairBase = 0x10000u, kPairA = 0x46440003u, kPairB = 0x46440004u;

        // class (b) sites of docs/data/mh1-enumerators.csv (MH-1, 64 methods). A site is hooked when its entry in
        // sPickHooked is true; Enable=1 stands down while any is not (no gaps). Hooks go through Pick (below).
        public static readonly string[] kPickSites = {
            "AcademicCareer.RefreshProfessors", "Daycare.UpdateDaycareChildren", "PrivateEye.FindAndAddFirstCoworker", "Career.ChooseBoss",
            "Occupation.AddCoworker", "PropertyData.PrivateLot.Dispose", "TrickOrTreatSituation.SendNPCTrickOrTreaters",
            "Athletic.FindSoccerOpponentAndSetSkill", "LogicSkill.FindSuitableChessRankOpponent", "MartialArts.FindSparTournamentOpponent",
            "AddRoommate.AddRoommate", "AddServoBot.AddServoBot", "AddSim.AddSim", "Demographics.Collect", "KillRoommate.SelectTarget",
            "RemoveRoommate.SelectTarget", "StoryAction.SelectRandomHousehold", "StoryAction.FindOccultSimDescription",
            "StoryAction.SelectRandomSimDescription", "FireFightingJob.FindSimToTrap", "PerformanceCareer.OnLevelUp",
            "NpcParty.GetCandidateHosts", "NpcParty.ScheduleUniversityWelcomeParty", "PromSituation.PushAllNpcTeensToLocationOneShot",
            "Secrets.GetFormatedString", "Demographics.ElderDensityDemographic.Value", "Demographics.VampirePopulationDemographic.Value",
            "Demographics.MermaidPopulationDemographic.Value", "Demographics.ServoBotPopulationDemographic.Value",
            "Demographics.WerewolfPopulationDemographic.Value", "Demographics.FairyPopulationDemographic.Value",
            "Demographics.WitchPopulationDemographic.Value", "NPCShowManager.GetRandomNPC", "PrivateEyeInteractions.Stakeout.InitiateCrimeToWitness",
            "LunarCycleManager.TriggerLunarEvents", "RoleManagerTask.Simulate", "ImprovedProtestSituation.ScheduleTodaysprotest",
            "NpcParty.GetRandomNpcCelebrityGuest", "SocialComponent.FindSimsOfRelationshipType", "OnlineDatingManager.OnlineDatingRecord.PopulateMatches",
            "SmartphoneModel.UpdateSimsToShow", "SpellBook.CastSpell.SpellSummon", "ShowStage.CreateAnNPCPerformer",
            "RoommateManager.RoommateValidation", "LunarCycleManager.PossiblySpawnZombie", "ResortManager.TryHaveWedding",
            "IndustrialOven.HireNewChef", "Household.FindSuitableVirtualHome", "WishingWell.WishForLove.CreateRomanticInterest",
            "Occupation.TryGetCandidateResidentialLots", "PetAdoption.CreatePetInNeighbor", "AddHorse.AddHorse", "AddPet.AddPet",
            "Demographics.PetPopulationDemographic.Value", "NpcBonfireParty.StartNpcBonfireParty", "NpcCostumeParty.StartNpcCostumeParty",
            "NpcFeastParty.StartNpcFeastParty", "NpcHouseParty.StartNpcHouseParty", "NpcJuiceKeggerParty.StartNpcJuiceKeggerParty",
            "NpcParty.StartNpcParty", "NpcPoolParty.StartNpcPoolParty", "NpcMasqueradeBallParty.StartNpcMasqueradeBallParty",
            "NpcTailgatingParty.StartNpcTailgatingParty", "NpcVictoryParty.StartNpcVictoryParty" };
        static readonly bool[] sPickHooked = new bool[kPickSites.Length];

        static int sEnable, sVerbose, sMaxGroup = 64, sPerTick = 1, sSimThread = -1;
        static bool sBooted, sHooksIn, sDamaged, sLoading, sSaving, sInMove;
        static string sStandDown;  // null = not stood down
        static int sHooksOk, sHooksAll, sSelfCheck;
        static string sBracket = "not registered", sKey;
        static readonly Dictionary<string, long> sC = new Dictionary<string, long>();
        static readonly FreezeCore.Limiter sLines = new FreezeCore.Limiter(5);

        // index of the store (dropped at quit): Sim id -> group, household id (original) -> group, facet rows by Sim id
        static readonly Dictionary<ulong, ulong> sSimGroup = new Dictionary<ulong, ulong>(), sHhGroup = new Dictionary<ulong, ulong>();
        static readonly Dictionary<ulong, int> sFacetRow = new Dictionary<ulong, int>();
        static readonly List<ulong> sFacetWords = new List<ulong>();
        static readonly List<int> sFreeRows = new List<int>();  // rows of Sims loaded back, reused before the list grows
        static readonly List<WeakReference> sEvicted = new List<WeakReference>();
        static FarDescTask sTask;
        static string sLastPass = "none";

        // ---- boot ----

        public static void Boot()
        {
            if (sBooted) return;
            // not known yet (docs/031 §16.2): BootLate runs once group 11 is decided (a late boot finds Find compiled: hooks n/m)
            if (!AtlasNative.Decided("fd", AtlasNative.kFarDesc, BootLate)) return;
            if (!AtlasNative.Has(AtlasNative.kFarDesc)) return;  // decided off: never call a missing internal call (AtlasNative.cs)
            try { sEnable = FarDescNative.Switch("Enable"); sVerbose = FarDescNative.Switch("Verbose"); sMaxGroup = FarDescNative.Switch("MaxGroupSims"); sPerTick = FarDescNative.Switch("MovesPerTick"); }
            catch (Exception) { return; }
            sBooted = true;
            if (sEnable < 1 || sEnable > 3) return;
            sSimThread = SafeSwitch("ThreadId");  // the tuning loader runs on the sim thread (no Thread class in the game's mscorlib)
            foreach (string c in FarDescCore.kCounters) sC[c] = 0;
            sSelfCheck = SelfCheck();
            bool nraas = NraasSp();
            if (sSelfCheck <= 0) StandDown("self-check FAIL");
            else if (nraas && sEnable != 2) StandDown("nraas-storyprogression (no census hook, MH-9)");
            if (sStandDown == null && sEnable != 2)
            {
                ApplyHooks();
                if (sHooksOk != sHooksAll) StandDown("hook-refused " + (sHooksAll - sHooksOk) + " of " + sHooksAll);
            }
            if (sStandDown == null && sEnable == 1 && Unhooked() > 0) StandDown("class-b-unhooked " + Unhooked() + " of " + kPickSites.Length + " (no gaps, MH-6)");
            if (sStandDown == null && sEnable == 1 && FarDescCore.Enable1Refusal() != null) StandDown(FarDescCore.Enable1Refusal());
            sBracket = SaveBracket.RegisterGate("fd", 40, delegate(string kind, LoadSaveFileInfo info, bool travelling) { return SaveGate(kind, travelling); }) ?? "ok";
            string post = SaveBracket.Register("fd", 50, delegate(string kind, bool travelling) { sSaving = true; return null; },
                delegate(object t, string kind, uint result) { SavePost(kind, result); });
            if (post != null) sBracket = post;
            // a load without a quit: the old world's index and key go first, so an inline load (LookupGate lets a load
            // through) never brings a group of the last world into this one (the store stays closed until Begin)
            World.OnWorldLoadStartedEventHandler += delegate { sLoading = true; IndexReset(); sKey = null; };
            World.OnWorldLoadFinishedEventHandler += delegate { string e = ReadyCore.Guard("fd load", delegate { OnLoadFinished(); }); if (e != null) AtlasNative.Say("atlas:fd " + e); }; // in a try: docs/052 §4.1
            World.OnWorldQuitEventHandler += delegate { string e = ReadyCore.Guard("fd quit", delegate { OnQuit(); }); if (e != null) AtlasNative.Say("atlas:fd " + e); };
            Say("atlas:fd on " + kVersion + " (Enable=" + sEnable + " " + Mode() + ", Verbose=" + sVerbose + ", MaxGroupSims=" + sMaxGroup + ", MovesPerTick=" + sPerTick
                + "), native " + SafeSwitch("Version") + ", self-check " + (sSelfCheck > 0 ? "PASS (" + sSelfCheck + " checks)" : "FAIL") + ", hooks " + sHooksOk + "/" + sHooksAll
                + ", pick sites " + (kPickSites.Length - Unhooked()) + "/" + kPickSites.Length + " hooked, save bracket " + sBracket
                + ", nraas storyprogression " + (nraas ? "loaded" : "absent") + ", boot " + sBootAt + (sStandDown != null ? ", STOOD DOWN: " + sStandDown : ""));
        }

        // Boot from the Instantiator static constructor (tuning load, before EA compiles Find): the swaps go in. Boot from
        // BootLate (app start or world load: atlas.asi registered group 11 after the script loaded): Find may be compiled
        // already, FreezeSwap then refuses, hooks n/m shows it and the store stands down (load-back only, nothing moves).
        public static void BootLate() { if (!sBooted) { sBootAt = "late"; Boot(); } }
        static string sBootAt = "static-ctor";

        static string Mode() { return sEnable == 1 ? "on" : sEnable == 2 ? "shadow" : sEnable == 3 ? "TEST moves" : "off"; }
        static int SafeSwitch(string n) { if (!AtlasNative.Has(AtlasNative.kFarDesc)) return -1; try { return FarDescNative.Switch(n); } catch (Exception) { return -1; } }
        static int Unhooked() { int n = 0; foreach (bool h in sPickHooked) if (!h) n++; return n; }

        static void StandDown(string why)
        {
            if (sStandDown != null) return;
            sStandDown = why;
            Say("atlas:fd stood down: " + why);
        }

        internal static void Say(string line) { if (AtlasNative.Has(AtlasNative.kFarDesc)) { try { FarDescNative.Log(line); } catch (Exception) { } } }
        static void Verbose(string kind, string line) { if (sVerbose == 1 && sLines.Allow(kind)) Say("atlas:fd v " + kind + " " + line); }
        static void Inc(string c, long n) { long v; sC.TryGetValue(c, out v); sC[c] = v + n; }
        static void Inc(string c) { Inc(c, 1); }
        static void Refuse(string what, int code, string detail)
        {
            if (sLines.Allow("refuse " + what.Split(' ')[0] + " " + code)) Say("atlas:fd refused " + what + " reason=" + FarDescCore.Reason(code) + (detail != null ? " " + detail : ""));
        }
        static void Error(string step, Exception e)
        {
            Inc("mhErrors");
            if (sLines.Allow("error " + step)) Say("atlas:fd ERROR step " + step + ": " + e.GetType().Name + ": " + e.Message);
        }

        static bool NraasSp()
        {
            foreach (Assembly a in AppDomain.CurrentDomain.GetAssemblies()) if (a.GetName().Name.StartsWith("NRaasStoryProgression")) return true;
            return false;
        }

        // in-game self-check of the pure parts (the offline one is tools/selftest/fardesc)
        static int SelfCheck()
        {
            int n = 0;
            try
            {
                FarDescCore.Facets f = new FarDescCore.Facets(); f.Id = 0x123; f.CareerLevel = 7; f.Flags = FarDescCore.kFPartner;
                ulong[] row = new ulong[8]; FarDescCore.Pack(f, row, 0);
                FarDescCore.Facets g = FarDescCore.Unpack(row, 0);
                if (g.Id != 0x123 || g.CareerLevel != 7 || g.Flags != FarDescCore.kFPartner) return 0; n++;
                FarDescCore.Record r = new FarDescCore.Record(); r.GroupId = 5; r.Add(FarDescCore.kSecSims, FarDescCore.U64s(new ulong[] { 9 }));
                byte[] b = FarDescCore.Encode(r); int why;
                FarDescCore.Record back = FarDescCore.Decode(b, b.Length, out why);
                if (back == null || back.GroupId != 5) return 0; n++;
                if (FarDescCore.Crc32(new byte[] { 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39 }, 0, 9) != 0xCBF43926u) return 0; n++;
                FarDescCore.Graph gr = new FarDescCore.Graph(); gr.AddSim(1, 10, FarDescCore.kSimHousehold); gr.AddSim(2, 20, 0); gr.AddSim(3, 30, 0); gr.AddEdge(1, 2, 1);
                int[] reason = new int[3], group = new int[3];
                if (gr.Compute(64, reason, group) != 1 || reason[1] != FarDescCore.kRRelated || reason[2] != FarDescCore.kOk) return 0; n++;
                if (!Holders.Holds(typeof(List<SimDescription>)) || !Holders.Holds(typeof(Dictionary<ulong, SimDescription>)) || !Holders.Holds(typeof(SimDescription[]))
                    || Holders.Holds(typeof(List<ulong>)) || Holders.Holds(typeof(Household))) return 0; n++;
            }
            catch (Exception) { return 0; }
            return n;
        }

        // ---- hooks (MH-5): by-id lookups; class (b) pick sites go through Pick ----

        static void Hook(Type target, string method, Type[] args, Type hook, string repl, string stub)
        {
            sHooksAll++;
            string why = FreezeSwap.Patch(target, method, args, hook, repl, stub);
            if (why == null) { sHooksOk++; return; }
            Inc("mhHookRefused");
            Say("atlas:fd hook-refused " + (target != null ? target.Name : "?") + "." + method + ": " + why);
        }

        // A class (b) site swap (FarDescSites.cs): counted in hooks n/m, and the site counts as hooked only when it went in
        internal static void Site(string key, Type target, string method, Type[] args, Type hook, string repl, string stub)
        {
            int i = Array.IndexOf(kPickSites, key), before = sHooksOk;
            if (i < 0) { Say("atlas:fd ERROR step site: " + key + " is not in the class (b) table"); return; }
            Hook(target, method, args, hook, repl, stub);
            if (sHooksOk > before) sPickHooked[i] = true;
        }

        // A site whose pool rule can never take a stored Sim (FarDescSites.kProven): covered without a swap
        internal static void Proven(string key)
        {
            int i = Array.IndexOf(kPickSites, key);
            if (i < 0) { Say("atlas:fd ERROR step site: " + key + " is not in the class (b) table"); return; }
            sPickHooked[i] = true;
        }

        // site hooks take EA's own path (same answer, same random draws) while nothing is stored
        internal static bool FarActive { get { return sSimGroup.Count > 0; } }

        static void ApplyHooks()
        {
            Hook(typeof(SimDescription), "Find", new Type[] { typeof(ulong) }, typeof(FdHooks), "FindHook", "FindOrig");
            Hook(typeof(Household), "Find", new Type[] { typeof(ulong) }, typeof(FdHooks), "HouseholdFindHook", "HouseholdFindOrig");
            Hook(typeof(MiniSimDescription), "Find", new Type[] { typeof(ulong) }, typeof(FdHooks), "MiniFindHook", "MiniFindOrig");
            FarDescSites.Apply();
            sHooksIn = sHooksOk == sHooksAll;
        }

        // SimDescription.Find miss path: a far Sim is loaded back (its group) when the gate is open
        internal static SimDescription FindMiss(ulong id)
        {
            ulong g;
            if (sInMove || !sSimGroup.TryGetValue(id, out g)) return null;
            Inc("mhFindMiss");
            int gate = Gate(true, true);
            if (gate != FarDescCore.kOk) { Refuse("find", gate, "sim " + id.ToString("x16")); return null; }
            if (Gate(true) != FarDescCore.kOk) Inc("mhFindGated");  // an inline load: paused, CAS, build, mid-save or travel
            if (Materialise(g, "find") != FarDescCore.kOk) return null;
            Inc("mhFindLoad");
            return FdHooks.FindOrig(id);  // only reached with the swap in
        }

        // MiniSimDescription.Find miss path: a stored Sim whose mini EA dropped (RemoveMSD, a travel clear) loads back;
        // EA's answer for the resident Sim is returned (its mini, or null as for any resident without one)
        internal static MiniSimDescription MiniFindMiss(ulong id)
        {
            if (sInMove || !sSimGroup.ContainsKey(id)) return null;
            Inc("mhMiniFind");
            return FindMiss(id) != null ? FdHooks.MiniFindOrig(id) : null;
        }

        internal static Household HouseholdFindMiss(ulong householdId)
        {
            ulong g;
            if (sInMove || !sHhGroup.TryGetValue(HhKey(householdId), out g)) return null;
            Inc("mhFindMiss");
            int gate = Gate(true, true);
            if (gate != FarDescCore.kOk) { Refuse("household-find", gate, "household " + householdId.ToString("x16")); return null; }
            if (Gate(true) != FarDescCore.kOk) Inc("mhFindGated");  // an inline load
            if (Materialise(g, "household-find") != FarDescCore.kOk) return null;
            Inc("mhFindLoad");
            return FdHooks.HouseholdFindOrig(householdId);
        }

        // ---- gate ----

        // restore: loading back (Materialise) is allowed while stood down or in shadow mode; moving out (Evict) is not
        // lookup: a load-back inside a by-id lookup or a pick (FarDescCore.LookupGate: also paused, CAS, build, mid-save)
        static int Gate(bool restore, bool lookup = false)
        {
            FarDescCore.GateInput g = new FarDescCore.GateInput();
            g.On = restore ? sEnable >= 1 && sEnable <= 3 : sEnable == 1 || sEnable == 3;
            g.StoodDown = sKey == null || (!restore && (sStandDown != null || sDamaged || !sHooksIn));
            g.SimThread = sSimThread > 0 && SafeSwitch("ThreadId") == sSimThread;
            g.Loading = sLoading; g.Saving = sSaving;
            try
            {
                g.Travel = GameStates.IsTravelling; g.Cas = GameStates.IsCasState; g.Build = GameStates.IsBuildBuyLikeState;
                g.Live = GameStates.IsLiveState; g.Paused = Sims3.Gameplay.Gameflow.CurrentGameSpeed == Sims3.SimIFace.Gameflow.GameSpeed.Pause;
            }
            catch (Exception) { g.Live = false; }
            g.StoreOk = true;
            return lookup ? FarDescCore.LookupGate(g) : FarDescCore.MoveGate(g);
        }

        // ---- MH-0: census and D0 commands ----

        static FieldInfo fMiniSims, fGenSim;

        // Script census of everything the heap holds per Sim (docs/045 §5 D0-a); one atlas:fd census line.
        public static Dictionary<string, object> Census()
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            int descs = 0, hhs = 0, sims = 0, pairs = 0, minis = 0, gen = 0, urn = 0, special = 0;
            try
            {
                foreach (Household h in Household.sHouseholdList)
                {
                    hhs++; if (Special(h)) special++;
                    foreach (SimDescription d in h.AllSimDescriptions) { descs++; if (d.CreatedSim != null) sims++; if (d.Genealogy != null) gen++; }
                }
                foreach (KeyValuePair<SimDescription, Dictionary<SimDescription, Relationship>> kv in Relationship.sAllRelationships) pairs += kv.Value.Count;
                pairs /= 2;
                if (fMiniSims == null) fMiniSims = typeof(MiniSimDescription).GetField("sMiniSims", kStat);
                IDictionary m = fMiniSims != null ? fMiniSims.GetValue(null) as IDictionary : null;
                minis = m != null ? m.Count : -1;
                foreach (Urnstone u in Sims3.Gameplay.Queries.GetObjects<Urnstone>()) if (u.DeadSimsDescription != null && u.DeadSimsDescription.Household == null) urn++;
            }
            catch (Exception e) { Error("census", e); }
            Inc("mhCensus");
            r["descriptions"] = descs; r["households"] = hhs; r["special"] = special; r["sims"] = sims; r["pairs"] = pairs; r["minis"] = minis;
            r["genealogy"] = gen; r["urnstones"] = urn; r["far"] = sSimGroup.Count; r["farGroups"] = CountGroups();
            Say("atlas:fd census descriptions=" + descs + " households=" + hhs + " special=" + special + " sims=" + sims + " pairs=" + pairs + " minis=" + minis
                + " genealogy=" + gen + " urnstones=" + urn + " far=" + sSimGroup.Count + " farGroups=" + CountGroups());
            return r;
        }

        static int CountGroups() { Dictionary<ulong, bool> g = new Dictionary<ulong, bool>(); foreach (ulong v in sSimGroup.Values) g[v] = true; return g.Count; }

        // D0-b (docs/045 §5): n townie households of one adult each, made by EA's own creation (Genetics.MakeSim,
        // Household.Create, Household.Add), then the census. Test worlds only: refused with a household on screen
        // unknown, in shadow and test modes only.
        public static int D0Step(int n)
        {
            if (sEnable != 2 && sEnable != 3) { Refuse("d0step", FarDescCore.kGOff, "(Enable 2 or 3 only)"); return -1; }
            if (Household.ActiveHousehold == null) { Refuse("d0step", FarDescCore.kGNotLive, "(no active household)"); return -1; }
            int made = 0;
            try
            {
                for (int i = 0; i < n; i++)
                {
                    SimDescription d = Genetics.MakeSim(CASAgeGenderFlags.Adult, i % 2 == 0 ? CASAgeGenderFlags.Male : CASAgeGenderFlags.Female, GameUtils.GetCurrentWorld(), 0xFFFFFFFFu);
                    if (d == null) break;
                    Household h = Household.Create();
                    h.Add(d);
                    made++;
                }
            }
            catch (Exception e) { Error("d0step", e); }
            Inc("mhStep");
            Say("atlas:fd d0 step made=" + made + " of " + n);
            Census();
            return made;
        }

        // D0-c: k relationships per NPC description to the next k NPCs in list order (EA's Relationship.Get, create)
        public static int D0Pairs(int k)
        {
            if (sEnable != 2 && sEnable != 3) { Refuse("d0pairs", FarDescCore.kGOff, "(Enable 2 or 3 only)"); return -1; }
            List<SimDescription> npc = new List<SimDescription>();
            Household act = Household.ActiveHousehold;
            if (act == null) { Refuse("d0pairs", FarDescCore.kGNotLive, "(no active household)"); return -1; }
            foreach (Household h in Household.sHouseholdList) if (h != act && !Special(h)) foreach (SimDescription d in h.AllSimDescriptions) npc.Add(d);
            int made = 0;
            try
            {
                for (int i = 0; i < npc.Count; i++)
                    for (int j = 1; j <= k && i + j < npc.Count; j++)
                        if (Relationship.Get(npc[i], npc[i + j], false) == null && Relationship.Get(npc[i], npc[i + j], true) != null) made++;
            }
            catch (Exception e) { Error("d0pairs", e); }
            Say("atlas:fd d0 pairs made=" + made + " k=" + k + " npc=" + npc.Count);
            Census();
            return made;
        }

        // ---- MH-2: related set R, far groups, pin reasons ----

        // pin-rules begin (Special, HasInventory; FarDescSites.kPinRulesHash, tools/selftest/fardesc/run.ts)
        static bool Special(Household h)
        {
            return h.IsSpecialHousehold || h.IsServiceNpcHousehold || h.IsTouristHousehold || h.IsPreviousTravelerHousehold || h.IsPetHousehold
                || h.IsAlienHousehold || h.IsMermaidHousehold || h.IsServobotHousehold || h.IsTravelHousehold || h.IsFutureDescendantHousehold;
        }

        static bool HasInventory(Household h)
        {
            try
            {
                if (h.SharedFamilyInventory != null && h.SharedFamilyInventory.Inventory != null && !h.SharedFamilyInventory.Inventory.IsEmpty) return true;
                if (h.SharedFridgeInventory != null && h.SharedFridgeInventory.Inventory != null && !h.SharedFridgeInventory.Inventory.IsEmpty) return true;
                // owned property (lots, rabbit holes): PropertyData.PrivateLot.Dispose and real-estate pay read it (docs/045 §8)
                if (h.RealEstateManager != null && h.RealEstateManager.AllProperties.Count > 0) return true;
            }
            catch (Exception) { return true; }  // unknown: keep resident
            return false;
        }
        // pin-rules end

        static SimDescription GenSim(Genealogy g)
        {
            if (g == null) return null;
            if (fGenSim == null) fGenSim = typeof(Genealogy).GetField("mSim", kInst);  // the field, never the getter (it calls Find)
            return fGenSim != null ? fGenSim.GetValue(g) as SimDescription : null;
        }

        sealed class Pass
        {
            public FarDescCore.Graph G = new FarDescCore.Graph();
            public int[] Reason, Group; public int Groups;
            public Dictionary<ulong, Household> Hh = new Dictionary<ulong, Household>();
            public Dictionary<ulong, SimDescription> Desc = new Dictionary<ulong, SimDescription>();
        }

        // pin-rules begin (Compute; FarDescSites.kPinRulesHash, tools/selftest/fardesc/run.ts)
        // One R pass over EA's roots (sim thread, no yield). null when the active household is unknown (all resident).
        static Pass Compute()
        {
            Household act = Household.ActiveHousehold;
            if (act == null) return null;
            SimDescription selected = null;
            try { if (PlumbBob.SelectedActor != null) selected = PlumbBob.SelectedActor.SimDescription; } catch (Exception) { }
            Pass p = new Pass();
            foreach (Household h in Household.sHouseholdList)
            {
                bool special = Special(h), home = h.LotHome != null, inv = !special && HasInventory(h);
                if (special) p.G.SpecialHousehold(h.HouseholdId);
                p.Hh[h.HouseholdId] = h;
                foreach (SimDescription d in h.AllSimDescriptions)
                {
                    int f = 0;
                    if (h == act) f |= FarDescCore.kSimHousehold;
                    if (d == selected) f |= FarDescCore.kSimSelected;
                    if (d.CreatedSim != null) f |= FarDescCore.kSimInstantiated;
                    if (home) f |= FarDescCore.kSimHomeLot;
                    if (inv) f |= FarDescCore.kSimInventory;
                    if (d.AssignedRole != null) f |= FarDescCore.kSimPinned;
                    p.G.AddSim(d.SimDescriptionId, h.HouseholdId, f);
                    p.Desc[d.SimDescriptionId] = d;
                }
            }
            foreach (KeyValuePair<SimDescription, Dictionary<SimDescription, Relationship>> kv in Relationship.sAllRelationships)
                foreach (SimDescription o in kv.Value.Keys)
                    if (kv.Key.SimDescriptionId < o.SimDescriptionId) p.G.AddEdge(kv.Key.SimDescriptionId, o.SimDescriptionId, FarDescCore.kEdgeRelationship);
            foreach (SimDescription d in p.Desc.Values)
            {
                Genealogy gn = d.Genealogy;
                if (gn != null)
                {
                    foreach (Genealogy x in gn.Parents) { SimDescription s = GenSim(x); if (s != null) p.G.AddEdge(d.SimDescriptionId, s.SimDescriptionId, FarDescCore.kEdgeGenealogy); }
                    foreach (Genealogy x in gn.Children) { SimDescription s = GenSim(x); if (s != null) p.G.AddEdge(d.SimDescriptionId, s.SimDescriptionId, FarDescCore.kEdgeGenealogy); }
                    SimDescription sp = GenSim(gn.Spouse); if (sp != null) p.G.AddEdge(d.SimDescriptionId, sp.SimDescriptionId, FarDescCore.kEdgeGenealogy);
                }
                Occupation oc = d.Occupation;
                if (oc != null)
                {
                    if (oc.Boss != null) p.G.AddEdge(d.SimDescriptionId, oc.Boss.SimDescriptionId, FarDescCore.kEdgeCoworker);
                    if (oc.Coworkers != null) foreach (SimDescription c in oc.Coworkers) if (c != null) p.G.AddEdge(d.SimDescriptionId, c.SimDescriptionId, FarDescCore.kEdgeCoworker);
                }
                if (d.Partner != null) p.G.AddEdge(d.SimDescriptionId, d.Partner.SimDescriptionId, FarDescCore.kEdgeRelationship);
            }
            foreach (Urnstone u in Sims3.Gameplay.Queries.GetObjects<Urnstone>())
            {
                SimDescription dd = u.DeadSimsDescription;
                if (dd != null && dd.Household == null) p.G.AddSim(dd.SimDescriptionId, 0, FarDescCore.kSimPinned);  // a physical object holds it
            }
            // every other holder (situations, opportunities, memories, rosters, objects, other mods): pinned, never moved
            string why = Holders.Scan(p.Desc.Values, delegate(SimDescription held) {
                if (held.Household != null) p.G.AddSim(held.SimDescriptionId, held.Household.HouseholdId, FarDescCore.kSimPinned);
            });
            if (why != null) { Refuse("pass", FarDescCore.kRUnknown, "holder scan: " + why + " (all resident this pass)"); return null; }
            p.Reason = new int[p.G.Count]; p.Group = new int[p.G.Count];
            p.Groups = p.G.Compute(sMaxGroup, p.Reason, p.Group);
            return p;
        }
        // pin-rules end

        // Shadow pass (all modes but off): sizes of R by rule, far Sims and groups; one line per sim hour.
        public static string Shadow()
        {
            if (sEnable < 1) return "off";
            Pass p;
            try { p = Compute(); }
            catch (Exception e) { Error("shadow", e); return "error"; }
            Inc("mhShadowPasses");
            if (p == null) { sLastPass = "unknown-scope (no active household): all resident"; Say("atlas:fd shadow " + sLastPass); return sLastPass; }
            int[] by = new int[64];
            int far = 0;
            for (int i = 0; i < p.Reason.Length; i++) { if (p.Reason[i] == FarDescCore.kOk) far++; else if (p.Reason[i] < by.Length) by[p.Reason[i]]++; }
            sC["mhRSize"] = p.Reason.Length - far; sC["mhFarSims"] = far; sC["mhFarGroups"] = p.Groups;
            sC["mhPinned"] = by[FarDescCore.kRPinned]; sC["mhGroupTooBig"] = by[FarDescCore.kRGroupTooBig];
            string rules = "";
            for (int c = 1; c < by.Length; c++) if (by[c] > 0) rules += " " + FarDescCore.Reason(c) + "=" + by[c];
            sLastPass = "sims=" + p.Reason.Length + " r=" + (p.Reason.Length - far) + " far=" + far + " groups=" + p.Groups + " unknownEdges=" + p.G.UnknownEdges + " stored=" + sSimGroup.Count + rules;
            Say("atlas:fd shadow " + sLastPass);
            return sLastPass;
        }

        // ---- MH-4: evict and materialise ----

        // EA's managed export / import of an IExportableContent (ScriptCore.DownloadContent, private, through reflection)
        static object sDc; static MethodInfo sExport, sImport;
        static bool DcReady()
        {
            if (sExport != null && sImport != null) return true;
            sDc = AppDomain.CurrentDomain.GetData("DownloadContent");
            if (sDc == null) return false;
            sExport = sDc.GetType().GetMethod("ExportManagedContent", kInst);
            sImport = sDc.GetType().GetMethod("ImportManagedContent", kInst);
            return sExport != null && sImport != null;
        }

        // A group of households and the pairs between them, as EA's export stream (HouseholdContents' shape without the
        // inventories: far households have none, HasInventory keeps those resident).
        sealed class GroupContent : IExportableContent
        {
            public List<Household> Hh = new List<Household>();
            public bool ExportContent(ResKeyTable rk, ObjectIdTable oid, IPropertyStreamWriter w)
            {
                w.WriteInt32(kChildCount, Hh.Count);
                Dictionary<ulong, SimDescription> all = new Dictionary<ulong, SimDescription>();
                for (int i = 0; i < Hh.Count; i++)
                {
                    IPropertyStreamWriter c = w.CreateChild((uint)i);
                    if (!Hh[i].ExportContent(rk, oid, c)) return false;
                    w.CommitChild();
                    foreach (SimDescription d in Hh[i].AllSimDescriptions) all[d.SimDescriptionId] = d;
                }
                int n = 0;
                foreach (SimDescription d in all.Values)
                {
                    Dictionary<SimDescription, Relationship> inner;
                    if (!Relationship.sAllRelationships.TryGetValue(d, out inner)) continue;
                    foreach (KeyValuePair<SimDescription, Relationship> kv in inner)
                    {
                        SimDescription o = kv.Key;
                        if (o.Household == d.Household || d.SimDescriptionId > o.SimDescriptionId || !all.ContainsKey(o.SimDescriptionId)) continue;  // same household: in its own export
                        IPropertyStreamWriter c = w.CreateChild(kPairBase + (uint)n++);
                        c.WriteUint64(kPairA, d.SimDescriptionId); c.WriteUint64(kPairB, o.SimDescriptionId);
                        kv.Value.ExportContent(rk, oid, c);
                        w.CommitChild();
                    }
                }
                w.WriteInt32(kPairCount, n);
                return true;
            }
            public bool ImportContent(ResKeyTable rk, ObjectIdTable oid, IPropertyStreamReader r)
            {
                int count, pairs;
                r.ReadInt32(kChildCount, out count, 0);
                Dictionary<ulong, SimDescription> all = new Dictionary<ulong, SimDescription>();
                bool travel = Household.IsTravelImport;
                Household.IsTravelImport = true;  // EA's id rule of a travel import: ids kept (Household.Members.ImportContent)
                try
                {
                    for (int i = 0; i < count; i++)
                    {
                        IPropertyStreamReader c = r.GetChild((uint)i);
                        if (c == null) return false;
                        Household h = Household.Create(false);
                        Hh.Add(h);
                        if (!h.ImportContent(rk, oid, c)) return false;
                        foreach (SimDescription d in h.AllSimDescriptions) all[d.SimDescriptionId] = d;
                    }
                }
                finally { Household.IsTravelImport = travel; }
                r.ReadInt32(kPairCount, out pairs, 0);
                for (int j = 0; j < pairs; j++)
                {
                    IPropertyStreamReader c = r.GetChild(kPairBase + (uint)j);
                    ulong a, b; SimDescription da, db;
                    if (c == null || !c.ReadUint64(kPairA, out a, 0) || !c.ReadUint64(kPairB, out b, 0) || !all.TryGetValue(a, out da) || !all.TryGetValue(b, out db)) return false;
                    Relationship rel = Relationship.Get(da, db, true);
                    if (rel == null) return false;
                    rel.ImportContent(rk, oid, c);
                }
                return true;
            }
        }

        static bool Export(GroupContent g, out byte[] keys, out ulong[] ids, out byte[] script)
        {
            keys = null; ids = null; script = null;
            if (!DcReady()) return false;
            object[] a = { g, null, null, null };
            if (!(bool)sExport.Invoke(sDc, a)) return false;
            ResKeyTable rk = a[1] as ResKeyTable; ObjectIdTable oid = a[2] as ObjectIdTable; MemoryStream ms = a[3] as MemoryStream;
            if (rk == null || oid == null || ms == null) return false;
            keys = rk.ByteArray; ids = oid.ObjectIdArray; script = ms.ToArray();
            return keys != null && ids != null && script != null;
        }

        static bool Import(GroupContent g, byte[] keys, ulong[] ids, byte[] script)
        {
            if (!DcReady()) return false;
            return (bool)sImport.Invoke(sDc, new object[] { g, keys, ids, script });
        }

        // fidelity census of a group (sorted by Sim id): what a lossy export would change
        static string GroupCensus(List<Household> hh)
        {
            List<string> rows = new List<string>();
            int pairs = 0; long liking = 0;
            Dictionary<ulong, bool> ids = new Dictionary<ulong, bool>();
            foreach (Household h in hh) foreach (SimDescription d in h.AllSimDescriptions) ids[d.SimDescriptionId] = true;
            foreach (Household h in hh)
            {
                rows.Add("h" + h.AllSimDescriptions.Count + "f" + h.FamilyFunds);
                foreach (SimDescription d in h.AllSimDescriptions)
                {
                    Occupation o = d.Occupation;
                    int skills = 0; try { foreach (Sims3.Gameplay.Skills.Skill s in d.SkillManager.List) if (s != null) skills = skills * 31 + (int)s.Guid * 7 + s.SkillLevel; } catch (Exception) { skills = -1; }  // which skills at which level
                    int traits = 0; try { foreach (Trait t in d.TraitManager.List) if (t != null) traits++; } catch (Exception) { traits = -1; }
                    rows.Add(d.SimDescriptionId.ToString("x16") + " a" + (uint)d.Age + " g" + (uint)d.Gender + " s" + (uint)d.Species + " t" + traits + " k" + skills
                        + " o" + (o != null ? ((ulong)o.Guid).ToString() + "/" + o.CareerLevel : "-") + " c" + d.CelebrityLevel + " x" + (uint)d.OccultManager.CurrentOccultTypes);
                    Dictionary<SimDescription, Relationship> inner;
                    if (Relationship.sAllRelationships.TryGetValue(d, out inner)) foreach (KeyValuePair<SimDescription, Relationship> x in inner) if (ids.ContainsKey(x.Key.SimDescriptionId)) { pairs++; liking += (long)Math.Round(x.Value.LTR.Liking * 100f); }
                }
            }
            rows.Sort(StringComparer.Ordinal);
            return string.Join(";", rows.ToArray()) + "|p" + pairs + "l" + liking;
        }

        // listed: live households leaving (the mini's instantiated bit cleared as EA's emigration does); not listed: a
        // materialise that failed half way (its Sims were not live before, so no mini flag to clear).
        // EA's SimDescription.Dispose sends its disposed event either way [verified, static].
        static void Dispose(List<Household> hh, bool listed)
        {
            foreach (Household h in hh)
            {
                if (h == null) continue;
                while (h.AllSimDescriptions.Count > 0)
                {
                    SimDescription d = h.AllSimDescriptions[0];
                    h.Remove(d);  // EA's emigration step; the last Remove moves out and destroys the household (dispose next tick)
                    // evict (listed): EA's own AddMiniSim inside Dispose makes or refreshes the Sim's mini (Rodney, docs/045 §8
                    // item 2: cross-world and travel code sees every stored Sim), then the mini reads Instantiated as in
                    // vanilla, where the Sim is still in this world. A rollback (not listed) adds none.
                    ulong id = d.SimDescriptionId;
                    d.Dispose(listed, false, listed);
                    if (listed)
                    {
                        MiniSimDescription m = MiniSimDescription.Find(id);
                        if (m != null) { m.Instantiated = true; Inc("mhMiniMade"); }
                    }
                }
                if (listed) QuietList(Household.sHouseholdList, h, false);  // now, not at the deferred dispose (docs/361 C6: a save in between)
                else { try { h.Destroy(); } catch (Exception) { } }
            }
        }

        // Snapshot of Dictionary<K,V>.generation (Mono mscorlib) of Relationship.sAllRelationships and of every inner
        // dictionary, put back after a move: EA code that is enumerating one of them (suspended in another task, or
        // the caller of a Find that loads a group) does not throw on its next MoveNext. Such a walk may see an added
        // pair or miss a removed one [inferred from the enumerator: slot index, stamp]. New inner dictionaries made by
        // the move have no enumerator yet.
        sealed class RelGuard
        {
            static FieldInfo fOuter, fInner;
            Dictionary<SimDescription, Dictionary<SimDescription, Relationship>> mOuter;
            uint mOuterGen;
            readonly List<KeyValuePair<Dictionary<SimDescription, Relationship>, uint>> mInner = new List<KeyValuePair<Dictionary<SimDescription, Relationship>, uint>>();

            internal static RelGuard Take()
            {
                RelGuard g = new RelGuard();
                try
                {
                    if (fOuter == null) { fOuter = typeof(Dictionary<SimDescription, Dictionary<SimDescription, Relationship>>).GetField("generation", kInst); fInner = typeof(Dictionary<SimDescription, Relationship>).GetField("generation", kInst); }
                    if (fOuter == null || fInner == null) return g;
                    g.mOuter = Relationship.sAllRelationships;
                    g.mOuterGen = (uint)fOuter.GetValue(g.mOuter);
                    foreach (Dictionary<SimDescription, Relationship> d in g.mOuter.Values) g.mInner.Add(new KeyValuePair<Dictionary<SimDescription, Relationship>, uint>(d, (uint)fInner.GetValue(d)));
                }
                catch (Exception) { g.mOuter = null; }
                return g;
            }

            internal void Restore()
            {
                if (mOuter == null) return;
                try
                {
                    fOuter.SetValue(mOuter, mOuterGen);
                    foreach (KeyValuePair<Dictionary<SimDescription, Relationship>, uint> kv in mInner) fInner.SetValue(kv.Key, kv.Value);
                }
                catch (Exception) { }
            }
        }

        // Add or remove without bumping List<T>._version (Mono mscorlib), so an EA foreach over the household list that is
        // suspended in another task, or that called Find, does not throw on its next MoveNext. Such a walk may then see
        // an added household or skip the one after a removed one [inferred from the enumerator: index plus version].
        static FieldInfo fListVersion;
        static void QuietList(List<Household> list, Household h, bool add)
        {
            if (fListVersion == null) fListVersion = typeof(List<Household>).GetField("_version", kInst);
            object v = fListVersion != null ? fListVersion.GetValue(list) : null;
            if (add) { if (!list.Contains(h)) list.Add(h); } else list.Remove(h);
            if (v != null) fListVersion.SetValue(list, v);
        }

        static FarDescCore.Facets FacetsOf(SimDescription d, Household h)
        {
            FarDescCore.Facets f = new FarDescCore.Facets();
            f.Id = d.SimDescriptionId;
            // a stored household has no home lot: w1 holds its funds and the Sim's blood-relation root bits (townie sites)
            f.HomeLot = h.LotHome != null ? h.LotHome.LotId : FarDescRulesTownie.PackW1(h.FamilyFunds, FarDescSitesTownie.RootBits(d));
            f.AgeGenderSpecies = (uint)d.Age | (uint)d.Gender | (uint)d.Species;
            try { f.Occult = (uint)d.OccultManager.CurrentOccultTypes; } catch (Exception) { }
            Occupation o = d.Occupation;
            if (o != null) { f.CareerKey = FarDescCore.Key32(o.Guid.ToString()); f.CareerLevel = o.CareerLevel; f.Flags |= FarDescCore.kFEmployed; }
            f.Celebrity = (int)d.CelebrityLevel;
            try { foreach (Trait t in d.TraitManager.List) if (t != null) FarDescCore.SetTrait(ref f, (ulong)t.Guid); } catch (Exception) { }
            if (d.Partner != null) f.Flags |= FarDescCore.kFPartner;
            if (d.IsPregnant) f.Flags |= FarDescCore.kFPregnant;
            if (d.IsDead) f.Flags |= FarDescCore.kFDead;
            if (d.IsFemale) f.Flags |= FarDescCore.kFFemale;
            try { if (Sims3.Gameplay.Roles.Role.IsSimValidForAnyRole(d)) f.Flags |= FarDescRulesTownie.kFRoleValid; } catch (Exception) { f.Flags |= FarDescRulesTownie.kFRoleValid; }  // unknown: may be valid
            f.World = FarDescCore.Key32(d.HomeWorld.ToString());
            f.HouseholdKey = (uint)h.HouseholdId;  // low 32 bits; sHhGroup is keyed the same way (HhKey)
            f.Stamp = SimClock.CurrentTicks;
            return f;
        }

        // Evicts one far group. kOk or the reason it was refused; nothing in the game changes on a refusal.
        static int Evict(Pass p, int group, out ulong gid)
        {
            gid = 0;
            if (!AtlasNative.Has(AtlasNative.kFarDesc)) return FarDescCore.kGOff; // never call a missing internal call (icall-guard-check)
            bool removing = false;
            int gate = Gate(false);
            if (gate != FarDescCore.kOk) return gate;
            GroupContent gc = new GroupContent();
            List<ulong> simIds = new List<ulong>(), hhIds = new List<ulong>();
            List<ulong> facets = new List<ulong>();
            for (int i = 0; i < p.Group.Length; i++)
            {
                if (p.Group[i] != group) continue;
                ulong hid = p.G.Household(i);
                Household h;
                if (hid == 0 || !p.Hh.TryGetValue(hid, out h)) return FarDescCore.kRPinned;  // an urnstone ghost cannot leave
                if (!gc.Hh.Contains(h)) { gc.Hh.Add(h); hhIds.Add(hid); }
            }
            if (hhIds.Count == 0) return FarDescCore.kMNotFound;
            gid = hhIds[0];  // group id = the first household's id (stable: ids are restored at materialise)
            SimDescription selected = null;
            try { if (PlumbBob.SelectedActor != null) selected = PlumbBob.SelectedActor.SimDescription; } catch (Exception) { return FarDescCore.kRUnknown; }
            Household act = Household.ActiveHousehold;
            if (act == null) return FarDescCore.kRUnknown;
            foreach (Household h in gc.Hh)
            {
                // pin-rules begin (Evict re-check)
                // re-checked now, never trusted from the pass (it may be older than earlier moves)
                if (h == act) return FarDescCore.kRHousehold;
                if (Special(h)) return FarDescCore.kRSpecial;
                if (h.LotHome != null) return FarDescCore.kRHomeLot;
                if (HasInventory(h)) return FarDescCore.kRInventory;
                foreach (SimDescription d in h.AllSimDescriptions)
                {
                    if (d == selected) return FarDescCore.kRSelected;
                    if (d.CreatedSim != null) return FarDescCore.kRInstantiated;
                    if (d.AssignedRole != null) return FarDescCore.kRPinned;
                    simIds.Add(d.SimDescriptionId);
                    ulong[] row = new ulong[8]; FarDescCore.Pack(FacetsOf(d, h), row, 0); facets.AddRange(row);
                }
            }
            // pin-rules end
            if (sEnable == 1)  // automatic moves only: a group loaded back within the last sim hour stays (more resident never opens a site)
                foreach (ulong id in simIds) { long at; if (sLoadedAt.TryGetValue(id, out at) && SimClock.CurrentTicks - at < FarDescCore.kTicksPerHour) return FarDescCore.kRPinned; }
            bool wasInMove = sInMove;
            RelGuard guard = RelGuard.Take();  // EA walks over the relationship dictionaries do not throw after our changes
            sInMove = true;
            try
            {
                byte[] keys, script; ulong[] ids;
                if (!Export(gc, out keys, out ids, out script)) return FarDescCore.kMExport;
                // fidelity census (members, ages, traits, skills and levels, careers, funds, pairs and liking) goes into
                // the record and is compared after the import at materialise. No dry import here: a copy imported into the
                // live game resolves partner, genealogy and career links to the live Sims by id, and EA's Dispose of that
                // copy would clear them (ClearPartner, LeaveAllJobs) and send disposed events [verified, static].
                string before = GroupCensus(gc.Hh);
                // the group's share of EA's demographics (FarDescSitesDemo), while it is still resident; it rides in the
                // facet section as share rows (word 0 = 0), so LoadIndex gets it with the facets, never reading the record
                Dictionary<uint, double> share = FarDescSitesDemo.ComputeShare(gc.Hh);
                if (share == null) { Verbose("demo", "no story-progression demographics now: group stays"); return FarDescCore.kMExport; }
                List<ulong> facetSection = new List<ulong>(facets); facetSection.AddRange(FarDescDemo.EncodeRows(share));
                FarDescCore.Record rec = new FarDescCore.Record(); rec.GroupId = gid; rec.Stamp = SimClock.CurrentTicks;
                rec.WorldKey = FarDescCore.Key32(GameUtils.GetCurrentWorld().ToString());
                rec.Add(FarDescCore.kSecSims, FarDescCore.U64s(simIds));
                rec.Add(FarDescCore.kSecFacets, FarDescCore.U64s(facetSection));
                rec.Add(FarDescCore.kSecHousehold, FarDescCore.HouseholdSection(gid, keys, ids, script));
                rec.Add(FarDescCore.kSecUpkeep, FarDescCore.U64s(hhIds));
                rec.Add(FarDescCore.kSecCensus, System.Text.Encoding.UTF8.GetBytes(before));
                byte[] bytes = FarDescCore.Encode(rec);
                if (bytes == null) return FarDescCore.kMFrame;
                int rc = FarDescNative.Put(sKey, gid, bytes, bytes.Length);
                if (rc != 0) { Inc("mhStoreFail"); Verbose("store", "put rc " + rc); return FarDescCore.kMStorePut; }
                byte[] back = ReadRecord(gid);
                if (back == null || back.Length != bytes.Length || FarDescCore.Crc32(back, 0, back.Length) != FarDescCore.Crc32(bytes, 0, bytes.Length))
                { Inc("mhStoreFail"); FarDescNative.Drop(sKey, gid); return FarDescCore.kMStoreGet; }
                Inc("mhStorePut"); Inc("mhStoreBytes", bytes.Length);
                DropKept(simIds, gid);  // older records kept after a materialise that hold any of these Sims (one record per Sim)
                // point of no return: EA's removal. A fault here leaves a half-removed group: the store stands down.
                foreach (Household h in gc.Hh) { sEvicted.Add(new WeakReference(h)); foreach (SimDescription d in h.AllSimDescriptions) sEvicted.Add(new WeakReference(d)); }
                removing = true;
                try { Dispose(gc.Hh, true); }
                catch (Exception e) { sDamaged = true; Error("evict-remove", e); StandDown("damaged: evict removal threw (group " + gid.ToString("x16") + ", record kept)"); }
                IndexAdd(gid, simIds, hhIds, facets);
                FarDescSitesDemo.ShareSet(gid, share);
                Inc("mhEvict"); Inc("mhEvictSims", simIds.Count);
                Say("atlas:fd evict group=" + gid.ToString("x16") + " households=" + hhIds.Count + " sims=" + simIds.Count + " bytes=" + bytes.Length);
                return sDamaged ? FarDescCore.kMRemove : FarDescCore.kOk;
            }
            catch (Exception e) { Error("evict", e); if (removing) { sDamaged = true; StandDown("damaged: evict threw after the removal began (record kept)"); return FarDescCore.kMRemove; } FarDescNative.Drop(sKey, gid); return FarDescCore.kMRollback; }
            finally { sInMove = wasInMove; guard.Restore(); }
        }

        // Records of materialised groups stay in work\ until the next load (a save that fails after the store commit
        // then still has them; at load, resident wins: LoadIndex drops them). Kept: Sim id -> group of such a record.
        static readonly Dictionary<ulong, ulong> sKept = new Dictionary<ulong, ulong>();
        static void DropKept(List<ulong> sims, ulong keep)
        {
            if (!AtlasNative.Has(AtlasNative.kFarDesc)) return; // never call a missing internal call (icall-guard-check)
            List<ulong> groups = new List<ulong>();
            foreach (ulong s in sims) { ulong g; if (sKept.TryGetValue(s, out g) && !groups.Contains(g)) groups.Add(g); }
            foreach (ulong s in sims) sKept.Remove(s);  // the new record holds them now
            foreach (ulong g in groups)
            {
                bool rest = false;  // other Sims of the old record still resident: keep it until the load (resident wins there)
                foreach (ulong v in sKept.Values) if (v == g) { rest = true; break; }
                if (rest || g == keep) continue;
                if (FarDescNative.Drop(sKey, g) != 0) { Inc("mhStoreFail"); Say("atlas:fd ERROR step drop-kept: group " + g.ToString("x16") + " not dropped (load resolves it, newest stamp wins)"); }
            }
        }

        static byte[] ReadRecord(ulong gid)
        {
            if (!AtlasNative.Has(AtlasNative.kFarDesc)) return null; // never call a missing internal call (icall-guard-check)
            int n = FarDescNative.GetLen(sKey, gid);
            if (n <= 0) return null;
            byte[] b = new byte[n];
            return FarDescNative.GetCopy(b) == n ? b : null;
        }

        static void IndexAdd(ulong gid, List<ulong> sims, List<ulong> hhs, List<ulong> facets)
        {
            for (int i = 0; i < sims.Count; i++)
            {
                sSimGroup[sims[i]] = gid; sPlace[sims[i]] = i;
                int row;
                if (!sFacetRow.TryGetValue(sims[i], out row))
                {
                    if (sFreeRows.Count > 0) { row = sFreeRows[sFreeRows.Count - 1]; sFreeRows.RemoveAt(sFreeRows.Count - 1); }
                    else { row = sFacetWords.Count / 8; for (int w = 0; w < 8; w++) sFacetWords.Add(0); }
                    sFacetRow[sims[i]] = row;
                }
                for (int w = 0; w < 8; w++) sFacetWords[row * 8 + w] = facets[i * 8 + w];
            }
            foreach (ulong h in hhs) sHhGroup[HhKey(h)] = gid;
            sC["mhStoreRecords"] = CountGroups(); IndexVersion++;
        }

        // bumped on every index change (site caches built from the facet rows key on it)
        internal static int IndexVersion;

        static ulong HhKey(ulong householdId) { return (uint)householdId; }  // the facet row holds 32 bits of it

        static void IndexRemove(ulong gid)
        {
            List<ulong> gone = new List<ulong>();
            foreach (KeyValuePair<ulong, ulong> kv in sSimGroup) if (kv.Value == gid) gone.Add(kv.Key);
            foreach (ulong s in gone) { sSimGroup.Remove(s); sPlace.Remove(s); int row; if (sFacetRow.TryGetValue(s, out row)) { sFacetRow.Remove(s); sFreeRows.Add(row); } }
            gone.Clear();
            foreach (KeyValuePair<ulong, ulong> kv in sHhGroup) if (kv.Value == gid) gone.Add(kv.Key);
            foreach (ulong h in gone) sHhGroup.Remove(h);
            FarDescSitesDemo.ShareDrop(gid);
            sC["mhStoreRecords"] = CountGroups(); IndexVersion++;
        }

        static FieldInfo fHhId, fHhCounter;

        // Loads one group back. kOk or why not; on a failure nothing stays half-imported and the record is kept.
        // Gate(true): loading back is allowed while stood down or in shadow mode (the way out); a lookup or pick loads
        // inline also while paused, in CAS, build or mid-save (LookupGate), the evictor's own load-back does not.
        // > 0 while a site runs EA's code over a narrowed Household.sHouseholdList (AddSim / AddServoBot factories): no
        // group loads then, so nothing is appended to the stand-in list and lost when the real one comes back
        internal static int NarrowDepth;

        static int Materialise(ulong gid, string why)
        {
            if (NarrowDepth > 0) { Inc("mhNarrowRefused"); return FarDescCore.kGNotLive; }
            int gate = Gate(true, why == "find" || why == "household-find" || why == "pick");
            if (gate != FarDescCore.kOk) return gate;
            bool wasInMove = sInMove;
            RelGuard guard = RelGuard.Take();  // EA walks over the relationship dictionaries do not throw after our changes
            sInMove = true;
            GroupContent gc = new GroupContent();
            try
            {
                byte[] b = ReadRecord(gid);
                if (b == null) { Inc("mhMaterialiseFail"); Refuse("materialise", FarDescCore.kMStoreGet, "group " + gid.ToString("x16") + " " + why); return FarDescCore.kMStoreGet; }
                Inc("mhStoreGet");
                int bad; FarDescCore.Record rec = FarDescCore.Decode(b, b.Length, out bad);
                if (rec == null) { Inc("mhMaterialiseFail"); Refuse("materialise", bad, "group " + gid.ToString("x16") + " " + why); return bad; }
                ulong hhSection; byte[] keys, script; ulong[] ids;
                ulong[] hhIds = FarDescCore.ToU64s(rec.First(FarDescCore.kSecUpkeep));
                if (!FarDescCore.ReadHouseholdSection(rec.First(FarDescCore.kSecHousehold), out hhSection, out keys, out ids, out script) || hhIds == null)
                { Inc("mhMaterialiseFail"); return FarDescCore.kMFrame; }
                foreach (ulong s in FarDescCore.ToU64s(rec.First(FarDescCore.kSecSims)) ?? new ulong[0])
                    if (ResidentFind(s) != null) { Inc("mhMaterialiseFail"); Refuse("materialise", FarDescCore.kMIdClash, "group " + gid.ToString("x16") + " sim " + s.ToString("x16")); return FarDescCore.kMIdClash; }
                if (!Import(gc, keys, ids, script) || gc.Hh.Count != hhIds.Length) throw new InvalidOperationException("import returned false or " + gc.Hh.Count + " of " + hhIds.Length + " households");
                // household ids as they were (Create gave new ones): Find by id and saved references stay right
                if (fHhId == null) { fHhId = typeof(Household).GetField("mHouseholdId", kInst); fHhCounter = typeof(Household).GetField("sHouseholdIdCounter", kStat); }
                for (int i = 0; i < gc.Hh.Count; i++)
                {
                    fHhId.SetValue(gc.Hh[i], hhIds[i]);
                    if (fHhCounter != null && Convert.ToUInt64(fHhCounter.GetValue(null)) <= hhIds[i]) fHhCounter.SetValue(null, Convert.ChangeType(hhIds[i] + 1, fHhCounter.FieldType));
                }
                byte[] cb = rec.First(FarDescCore.kSecCensus);  // fidelity: the census at evict against the imported group
                string want = cb != null ? System.Text.Encoding.UTF8.GetString(cb) : null, got = GroupCensus(gc.Hh);
                if (want != null && want != got)
                {
                    Inc("mhFidelityFail");  // no way back to the evicted state: the imported group stays, the difference is logged
                    Say("atlas:fd ERROR step fidelity: group " + gid.ToString("x16") + " census differs after import (" + want.Length + " / " + got.Length + " chars)");
                    Verbose("fidelity", "group " + gid.ToString("x16") + " evict " + want + " import " + got);
                }
                Upkeep(gc.Hh, rec.Stamp);
                foreach (Household h in gc.Hh) QuietList(Household.sHouseholdList, h, true);  // one step, no yield since the import
                int sims = 0;
                foreach (Household h in gc.Hh)
                    foreach (SimDescription d in h.AllSimDescriptions)
                    {
                        sims++;
                        sLoadedAt[d.SimDescriptionId] = SimClock.CurrentTicks;
                        sKept[d.SimDescriptionId] = gid;  // the record stays in work\ (DropKept, LoadIndex)
                        MiniSimDescription m = MiniSimDescription.Find(d.SimDescriptionId);
                        if (m != null) m.Instantiated = true;  // evict cleared it as EA's emigration does
                    }
                IndexRemove(gid);
                Inc("mhMaterialise"); Inc("mhMaterialiseSims", sims);
                Say("atlas:fd materialise group=" + gid.ToString("x16") + " households=" + gc.Hh.Count + " sims=" + sims + " why=" + why + " days=" + FarDescCore.DaysCrossed(rec.Stamp, SimClock.CurrentTicks, 0));
                return FarDescCore.kOk;
            }
            catch (Exception e)
            {
                Error("materialise", e); Inc("mhMaterialiseFail"); Inc("mhRollback");
                foreach (Household h in gc.Hh) QuietList(Household.sHouseholdList, h, false);
                try { Dispose(gc.Hh, false); } catch (Exception e2) { sDamaged = true; Error("materialise-rollback", e2); StandDown("damaged: materialise rollback threw"); }
                return FarDescCore.kMImport;
            }
            finally { sInMove = wasInMove; guard.Restore(); }
        }

        // ---- MH-7: closed forms applied at materialisation ----

        static PropertyInfo pAgingYears; static FieldInfo fAgingYears;

        // Aging: every day callback EA ran while the group was away adds 1 / SimDaysPerAgingYear to each aging state
        // (AgingManager.DayPassedCallback); a transition that fell due runs at EA's next callback [inferred: the add
        // branch read, the transition branch not]. Pairs between members decay as EA's daily pass would (DecayPairs).
        static void Upkeep(List<Household> hh, long stamp)
        {
            long now = SimClock.CurrentTicks, days = FarDescCore.DaysCrossed(stamp, now, 0);
            if (days <= 0) return;
            Inc("mhUpkeepDays", days);
            float perDay = 0f;
            try { perDay = 1f / AgingManager.Singleton.SimDaysPerAgingYear; } catch (Exception) { }
            foreach (Household h in hh)
                foreach (SimDescription d in h.AllSimDescriptions)
                {
                    object st = d.AgingState;
                    if (st == null || perDay <= 0f) continue;
                    if (pAgingYears == null && fAgingYears == null)
                    {
                        pAgingYears = st.GetType().GetProperty("AgingYearsPassedSinceLastTransition", kInst);
                        if (pAgingYears == null || !pAgingYears.CanWrite) { pAgingYears = null; fAgingYears = st.GetType().GetField("AgingYearsPassedSinceLastTransition", kInst); }
                    }
                    if (pAgingYears != null) pAgingYears.SetValue(st, (float)pAgingYears.GetValue(st, null) + perDay * days, null);
                    else if (fAgingYears != null) fAgingYears.SetValue(st, (float)fAgingYears.GetValue(st) + perDay * days);
                }
            DecayPairs(hh, days);
            CareerCatchUp(hh, stamp, now);
        }

        // Careers of Sims without a Sim object, k work days away. Pay: none, as EA's FinishWorking pays only from the
        // start-of-work stamp the work interaction sets [verified, static]. Bills: none, far households have no home lot
        // (pinned resident) and EA's bills come through a lot's mailbox [inferred]. Performance: unchanged without the
        // work interaction [inferred]. Demotion: EA's day-end DemotionChecker would have started its demotion path on the
        // first work day crossed; it runs once now (EA's own method: demotes at <= -100, else adds the warning alarm when
        // under kDemotionThreshold) [inferred: the today-checks of the day-end handler make a plain replay wrong].
        static MethodInfo mDemotion;
        static void CareerCatchUp(List<Household> hh, long stamp, long now)
        {
            foreach (Household h in hh)
                foreach (SimDescription d in h.AllSimDescriptions)
                {
                    Career c = d.Occupation as Career;
                    if (c == null || d.CreatedSim != null) continue;
                    try
                    {
                        int work = FarDescCore.WorkDays(stamp, now, (int)c.DaysOfWeekToWork, (long)(c.FinishTime * FarDescCore.kTicksPerHour));
                        if (work <= 0) continue;  // DemotionChecker tests its own (private, tuned) threshold
                        if (mDemotion == null) mDemotion = typeof(Career).GetMethod("DemotionChecker", kInst);
                        if (mDemotion == null) continue;
                        mDemotion.Invoke(c, null);
                        Inc("mhUpkeepCareer");
                    }
                    catch (Exception e) { Error("career", e); }
                }
        }

        static FieldInfo fGenie;
        static bool Genie(Relationship r)
        {
            if (fGenie == null) fGenie = typeof(Relationship).GetField("mIsGenieWishRelationship", kInst);
            return fGenie == null || (bool)fGenie.GetValue(r);  // field missing: treat as a skipped pair (no decay)
        }

        // EA's DecayAll for a pair of NPCs without Sim objects, k days: pairs that EA's pass skips are skipped (long
        // distance friend, boarding school, genie wish, a state younger than its hold time); liking above 0 falls by
        // (STC decay + LTR decay) x the NPC multiplier per day, through EA's own UpdateLiking (which moves the LTR state).
        // Not done (inferred harmless for Sims nobody sees, docs/045 §3.5 open): the super-friendly skip, the
        // learn-info step for blood relatives, romance visibility decay, the distant-friend bit.
        static void DecayPairs(List<Household> hh, long days)
        {
            Dictionary<ulong, SimDescription> mine = new Dictionary<ulong, SimDescription>();
            foreach (Household h in hh) foreach (SimDescription d in h.AllSimDescriptions) mine[d.SimDescriptionId] = d;
            foreach (SimDescription d in mine.Values)
            {
                Dictionary<SimDescription, Relationship> inner;
                if (!Relationship.sAllRelationships.TryGetValue(d, out inner)) continue;
                foreach (KeyValuePair<SimDescription, Relationship> kv in inner)
                {
                    SimDescription o = kv.Key; Relationship r = kv.Value;
                    if (d.SimDescriptionId >= o.SimDescriptionId || !mine.ContainsKey(o.SimDescriptionId)) continue;
                    try
                    {
                        if (Genie(r) || d.TraitManager.HasElement(TraitNames.LongDistanceFriend) || o.TraitManager.HasElement(TraitNames.LongDistanceFriend)
                            || d.IsEnrolledInBoardingSchool() || o.IsEnrolledInBoardingSchool()) continue;
                        for (long k = 0; k < days && r.LTR.Liking > 0f; k++)
                        {
                            float step = (STCData.Get(r.STC.CurrentSTC).LTRDecayFromAbove + LTRData.Get(r.LTR.CurrentLTR).LTRDecayFromAbove) * SocialComponent.NPCRelationshipDecayMultiplier;
                            r.LTR.UpdateLiking(step);
                            if (r.LTR.Liking < 0f) r.LTR.SetLiking(0f);
                        }
                        Inc("mhUpkeepPairs");
                    }
                    catch (Exception e) { Error("decay", e); }
                }
            }
        }

        // ---- MH-6: class (b) picks over the full pool ----

        sealed class PickSource : FarDescCore.IPickSource
        {
            public IList<SimDescription> Residents; public Predicate<SimDescription> Test; public SimDescription Chosen;
            public int Rand(int n) { return RandomUtil.GetInt(0, n - 1); }
            public bool AcceptResident(int i) { bool ok = Test(Residents[i]); if (ok) Chosen = Residents[i]; return ok; }
            public bool AcceptFar(ulong id)
            {
                ulong g;
                if (sSimGroup.TryGetValue(id, out g) && Materialise(g, "pick") != FarDescCore.kOk) { PickFail(); return false; }  // not stored: loaded with an earlier draw's group
                SimDescription d = ResidentFind(id);
                if (d == null) { PickFail(); return false; }
                bool ok = d != null && Test(d);
                if (ok) Chosen = d;
                return ok;
            }
        }

        // For a class (b) site hook: uniform pick over EA's resident candidates plus every far Sim whose facets pass the
        // site's superset filter; EA's own test decides every drawn candidate (far ones after they are loaded back).
        public static SimDescription Pick(int site, IList<SimDescription> residents, FarDescCore.FacetFilter filter, Predicate<SimDescription> eaTest)
        {
            Inc("mhPick");
            List<ulong> far = new List<ulong>();
            if (filter != null && sSimGroup.Count > 0)
            {
                ulong[] row = new ulong[8];
                foreach (KeyValuePair<ulong, int> kv in sFacetRow)
                {
                    for (int w = 0; w < 8; w++) row[w] = sFacetWords[kv.Value * 8 + w];
                    if (filter.Accepts(FarDescCore.Unpack(row, 0))) far.Add(kv.Key);
                }
            }
            else if (filter == null && sSimGroup.Count > 0) { Inc("mhUnhookedPick"); Refuse("pick " + (site >= 0 && site < kPickSites.Length ? kPickSites[site] : "?"), FarDescCore.kPNoFacets, null); }
            PickSource src = new PickSource { Residents = residents, Test = eaTest };
            FarDescCore.PickResult r = FarDescCore.Pick(residents.Count, far, src, new int[residents.Count + far.Count]);
            Inc("mhPickFar", r.FarLoads); Inc("mhPickFarRejected", r.FarRejected);
            return r.Found ? src.Chosen : null;
        }


        sealed class HouseholdSource : FarDescCore.IPickSource
        {
            public IList<Household> Residents; public Predicate<Household> Test; public Household Chosen;
            public int Rand(int n) { return RandomUtil.GetInt(0, n - 1); }
            public bool AcceptResident(int i) { bool ok = Test(Residents[i]); if (ok) Chosen = Residents[i]; return ok; }
            public bool AcceptFar(ulong key)
            {
                ulong g;
                if (sHhGroup.TryGetValue(key, out g) && Materialise(g, "pick") != FarDescCore.kOk) { PickFail(); return false; }
                Household h = null;
                foreach (Household x in Household.sHouseholdList) if (HhKey(x.HouseholdId) == key) { h = x; break; }
                if (h == null) { PickFail(); return false; }
                bool ok = Test(h);
                if (ok) Chosen = h;
                return ok;
            }
        }

        // Uniform household pick over EA's resident pool plus every stored household (by its 32-bit key); EA's test
        // decides every drawn one, far ones after their group is loaded back.
        internal static Household PickHousehold(string site, IList<Household> residents, Predicate<Household> eaTest)
        {
            Inc("mhPick");
            List<ulong> far = new List<ulong>(sHhGroup.Keys);
            HouseholdSource src = new HouseholdSource { Residents = residents, Test = eaTest };
            FarDescCore.PickResult r = FarDescCore.Pick(residents.Count, far, src, new int[residents.Count + far.Count]);
            Inc("mhPickFar", r.FarLoads); Inc("mhPickFarRejected", r.FarRejected);
            return r.Found ? src.Chosen : null;
        }

        // Far Sim ids whose facet rows pass the filter, in store order (for first-match sites)
        internal static List<ulong> FarMatching(FarDescCore.FacetFilter filter)
        {
            List<ulong> far = new List<ulong>();
            FarDescCore.Facets f;
            foreach (ulong id in FarSimIds()) if (FacetOf(id, out f) && filter.Accepts(f)) far.Add(id);
            return far;
        }

        // Store order = the order Materialise would append the Sims if every stored group were loaded back now in
        // eviction order: groups by eviction stamp (facet w7), then group id, then the Sim's place in its group (household
        // order, then EA's member order, as the export wrote them). Order-sensitive sites (the role scan, first-match
        // sites) walk stored Sims in this order after the residents, which is the list EA would walk after those loads.
        static readonly Dictionary<ulong, int> sPlace = new Dictionary<ulong, int>();
        static int StoreOrder(ulong a, ulong b)
        {
            FarDescCore.Facets fa, fb; FacetOf(a, out fa); FacetOf(b, out fb);
            int pa, pb; sPlace.TryGetValue(a, out pa); sPlace.TryGetValue(b, out pb);
            ulong ga, gb; sSimGroup.TryGetValue(a, out ga); sSimGroup.TryGetValue(b, out gb);
            return FarDescCore.CompareStoreOrder(fa.Stamp, ga, pa, fb.Stamp, gb, pb);
        }

        // site helpers (FarDescSites*.cs): the stored Sims' ids and household keys in store order, one facet row by id
        // (sorted once per index change; callers get their own copy)
        static List<ulong> sOrder; static int sOrderVer = -1;
        internal static List<ulong> FarSimIds()
        {
            if (sOrder == null || sOrderVer != IndexVersion) { sOrder = new List<ulong>(sFacetRow.Keys); sOrder.Sort(StoreOrder); sOrderVer = IndexVersion; }
            return new List<ulong>(sOrder);
        }
        internal static List<ulong> FarHouseholdKeys() { return new List<ulong>(sHhGroup.Keys); }
        internal static bool FacetOf(ulong id, out FarDescCore.Facets f)
        {
            int row; f = new FarDescCore.Facets();
            if (!sFacetRow.TryGetValue(id, out row)) return false;
            ulong[] w = new ulong[8];
            for (int i = 0; i < 8; i++) w[i] = sFacetWords[row * 8 + i];
            f = FarDescCore.Unpack(w, 0);
            return true;
        }
        internal static int SiteIndex(string key) { return Array.IndexOf(kPickSites, key); }
        internal static void Count(string counter) { Inc(counter); }
        internal static void Count(string counter, long n) { Inc(counter, n); }
        internal static bool SiteHooked(string key) { int i = SiteIndex(key); return i >= 0 && sPickHooked[i]; }
        // a swap a site needs besides its own (counted in hooks n/m); true when it went in
        internal static bool Swap(Type target, string method, Type[] args, Type hook, string repl, string stub) { int before = sHooksOk; Hook(target, method, args, hook, repl, stub); return sHooksOk > before; }

        // Loads the stored Sim's group if needed; the Sim, or null when it cannot come back now
        // a drawn stored Sim that could not come back (gate, import): counted; LoadFailures lets a site tell an empty pool
        // from a pool whose draw lost a candidate (then it must not run a create-a-household fallback)
        internal static int LoadFailures;
        static void PickFail() { Inc("mhPickFallback"); LoadFailures++; }

        internal static SimDescription LoadFar(ulong id)
        {
            ulong g;
            if (sSimGroup.TryGetValue(id, out g) && Materialise(g, "pick") != FarDescCore.kOk) { PickFail(); return null; }
            SimDescription d = ResidentFind(id);
            if (d == null) PickFail();
            return d;
        }
        // ---- the evictor task, load, save, quit ----

        // low byte of Native.OopState: 2 = armed; -1 when the oop internal calls are not registered (never called then)
        static int OopState()
        {
            if (!AtlasNative.Has(AtlasNative.kOop)) return -1;
            try { return Native.OopState() & 0xFF; } catch (Exception) { return -1; }
        }

        // EA's own answer, never the store's (the hook's stub only when the swap is in)
        static SimDescription ResidentFind(ulong id) { return sHooksIn ? FdHooks.FindOrig(id) : SimDescription.Find(id); }

        static void OnLoadFinished()
        {
            sLoading = false;
            if (sEnable < 1) return;
            if (sTask != null) { sTask.Running = false; sTask = null; }  // a reload without a quit
            IndexReset();
            if (sStandDown == null && sEnable == 1 && OopState() != 2) StandDown("oop-not-armed (state " + OopState() + "; [PagedLots] Oop=1 is the dependency gate): stored groups load back");
            if (sStandDown == null && sEnable != 2 && NraasSp()) StandDown("nraas-storyprogression (loaded after boot; no census hook, MH-9): stored groups load back");
            try { sKey = LoadSaveManager.GetCurrentGameGuid().ToString("x16"); } catch (Exception) { sKey = null; }
            if (sKey == null || sKey == "0000000000000000") { Say("atlas:fd load: no game guid, store closed this session"); sKey = null; }
            if (sKey != null) LoadIndex();
            sTask = new FarDescTask();
            Simulator.AddObject(sTask);
        }

        // work\ = save\, then the index from the facet rows. Resident wins: a record holding a Sim the loaded .sims3 has
        // (a materialised group kept in work\, or an older .sims3 with the same game guid) is dropped. Two records
        // holding one Sim: the newer stamp wins.
        static void LoadIndex()
        {
            int n = FarDescNative.Begin(sKey);
            int loaded = 0, bad = 0, resident = 0, older = 0;
            Dictionary<ulong, long> stampOf = new Dictionary<ulong, long>();
            if (n > 0) n = FarDescNative.Scan(sKey);
            List<ulong> gids = new List<ulong>();
            for (int i = 0; i < n; i++) gids.Add(FarDescNative.ScanId(i));  // ScanId reads the list Scan made; FacetLoad does not touch it
            foreach (ulong gid in gids)
            {
                int rows = FarDescNative.FacetLoad(sKey, gid);
                if (rows <= 0) { bad++; continue; }
                List<ulong> ids = new List<ulong>(), facets = new List<ulong>(), shareRows = new List<ulong>();
                for (int s = 0; s < rows; s++)
                {
                    ulong w0 = FarDescNative.FacetWord(s, 0);
                    if (w0 == 0) { for (int w = 0; w < 8; w++) shareRows.Add(FarDescNative.FacetWord(s, w)); continue; }  // demographic share row
                    ids.Add(w0); for (int w = 0; w < 8; w++) facets.Add(FarDescNative.FacetWord(s, w));
                }
                int sims = ids.Count;
                if (sims == 0) { bad++; continue; }
                bool live = false;
                foreach (ulong id in ids) if (ResidentFind(id) != null) { live = true; break; }
                if (live) { resident++; if (FarDescNative.Drop(sKey, gid) != 0) Inc("mhStoreFail"); continue; }
                long stamp = (long)facets[7];
                ulong other = 0;
                foreach (ulong id in ids) { ulong g; if (sSimGroup.TryGetValue(id, out g)) { other = g; break; } }
                if (other != 0)
                {
                    older++;
                    ulong loser = stampOf[other] >= stamp ? gid : other;
                    if (FarDescNative.Drop(sKey, loser) != 0) Inc("mhStoreFail");
                    if (loser == gid) continue;
                    IndexRemove(other); stampOf.Remove(other);
                }
                // household ids of the group are in the record only; the facet's household key (low 32 bits) finds them
                List<ulong> hh = new List<ulong>();
                for (int s = 0; s < sims; s++) { ulong k = facets[s * 8 + 6] >> 32; if (!hh.Contains(k)) hh.Add(k); }
                IndexAdd(gid, ids, hh, facets);
                Dictionary<uint, double> share = FarDescDemo.DecodeRows(shareRows);
                // a record without share rows is older than the share rows and the extended facets (funds, root bits,
                // role flag in w1 and flag 15): its rows would make site filters refuse what EA takes, so it loads back
                if (share == null || !FarDescDemo.HasShareRow(shareRows)) { Inc("mhDemoNoShare"); sLegacy.Add(gid); Verbose("demo", "group " + gid.ToString("x16") + " is an older record: it loads back"); }
                else FarDescSitesDemo.ShareSet(gid, share);
                stampOf[gid] = stamp;
                loaded++;
            }
            Say("atlas:fd load key=" + sKey + " begin=" + n + " records=" + loaded + " bad=" + bad + " resident=" + resident + " older=" + older
                + " sims=" + sSimGroup.Count + " kb=" + (n > 0 ? FarDescNative.Bytes(sKey) : 0) + " thread=" + sSimThread + "/" + SafeSwitch("ThreadId")
                + (sSimGroup.Count > 0 && (sStandDown != null || sEnable == 2) ? " (loading every group back: " + (sStandDown ?? "Enable=2") + ")" : ""));
        }

        // Store commit before EA writes the .sims3 (gate, order 40): save\ then holds every group the new .sims3 lacks.
        // A failed commit refuses a normal save (kRefuseCode; nothing written) and loads every group back; a travel
        // save cannot be refused (logged). Materialised groups stay in work\ (resident wins at load), so a save that
        // fails after the commit loses nothing either.
        static uint SaveGate(string kind, bool travelling)
        {
            sSaving = true;
            if (sKey == null) return 0;
            int rc = FarDescNative.Commit(sKey, sKey);
            if (rc == 0) { Inc("mhSaveWrites"); return 0; }
            Inc("mhSaveFail"); sRestore = true;
            Say("atlas:fd ERROR step save-commit: rc=" + rc + " (" + kind + ")" + (kind == "save" ? ", save refused" : ", travel save goes on") + "; every group loads back");
            StandDown("store commit failed (rc " + rc + ")");
            return kind == "save" ? SaveBracket.kRefuseCode : 0u;
        }

        static void SavePost(string kind, uint result)
        {
            sSaving = false;
            if (sKey == null || result != 0) return;
            string now = sKey;
            try { now = LoadSaveManager.GetCurrentGameGuid().ToString("x16"); } catch (Exception) { }
            if (now == sKey || now == "0000000000000000") return;
            Say("atlas:fd save key changed " + kind + ": " + sKey + " -> " + now + " (Save As): the store moves to the new key");
            int rc = FarDescNative.Commit(sKey, now);
            if (rc == 0) sKey = now;
            else { Inc("mhSaveFail"); sRestore = true; Say("atlas:fd ERROR step save-as-commit: rc=" + rc + " (" + kind + "); every group loads back"); StandDown("store commit failed (rc " + rc + ")"); }
        }

        static bool sRestore;

        // Loads every stored group back (stood down, shadow mode, failed commit): from the task, one group per pass
        static void RestoreStep()
        {
            foreach (ulong g in sSimGroup.Values)
            {
                if (sRestoreFailed.ContainsKey(g)) continue;
                int rc = Materialise(g, "restore");
                bool gateClosed = rc >= FarDescCore.kGOff && rc < FarDescCore.kMExport;
                if (rc != FarDescCore.kOk && !gateClosed)  // not a closed gate: give up on this group (logged)
                { if (rc != FarDescCore.kOk) { sRestoreFailed[g] = true; Refuse("restore", rc, "group " + g.ToString("x16") + " stays in the store"); } }
                return;  // the index changed (or the gate is closed): next pass
            }
            sRestore = false;
        }
        static readonly Dictionary<ulong, bool> sRestoreFailed = new Dictionary<ulong, bool>();

        // older records found at load (LoadIndex): one group back per pass; a closed gate waits, a failure is logged once
        static readonly List<ulong> sLegacy = new List<ulong>();
        static void LegacyStep()
        {
            ulong g = sLegacy[0];
            if (!sSimGroup.ContainsValue(g)) { sLegacy.RemoveAt(0); return; }
            int rc = Materialise(g, "legacy");
            if (rc == FarDescCore.kOk) { sLegacy.RemoveAt(0); Inc("mhLegacyLoad"); }
            else if (!(rc >= FarDescCore.kGOff && rc < FarDescCore.kMExport)) { sLegacy.RemoveAt(0); Refuse("legacy", rc, "group " + g.ToString("x16") + " stays in the store"); }
        }

        // Sim id -> sim ticks of its last load-back: AutoEvict leaves a group loaded within the last sim hour (a site that
        // just loaded it, Prom's teens, a role pass may still hold it in a list across EA's sleeps)
        static readonly Dictionary<ulong, long> sLoadedAt = new Dictionary<ulong, long>();

        static void IndexReset()
        {
            sSimGroup.Clear(); sHhGroup.Clear(); sFacetRow.Clear(); sFacetWords.Clear(); sFreeRows.Clear(); sEvicted.Clear(); sKept.Clear(); sRestoreFailed.Clear(); sPlace.Clear();
            sLegacy.Clear(); sLoadedAt.Clear(); FarDescSitesTownie.Reset();
            FarDescSitesDemo.ShareReset(); IndexVersion++;
            sC["mhStoreRecords"] = 0;
        }

        static void OnQuit()
        {
            if (sTask != null) { sTask.Running = false; sTask = null; }
            IndexReset(); sKey = null; sLastPass = "none"; sLines.Reset(); sRestore = false; Holders.Reset();
            Inc("mhQuitReset");
            // native half too (F10): the host's copy, the ops kept until on disk and the host mode go; sizes read back 0
            try { Inc("mhQuitPendDropped", FarDescNative.Quit()); } catch (Exception e) { Error("quit", e); }
            int ops = SafeSwitch("PendOps"), kb = SafeSwitch("PendKB"), mode = SafeSwitch("Host");
            if (ops != 0 || kb != 0 || mode != 0) { Inc("mhQuitNativeLeft"); Say("atlas:fd ERROR step quit: native store not reset (ops=" + ops + " kb=" + kb + " host=" + mode + ")"); }
        }

        // weak references of evicted objects still alive after collections ran (checked hourly, no forced GC)
        static void CheckEvicted()
        {
            int alive = 0;
            for (int i = sEvicted.Count - 1; i >= 0; i--) { if (sEvicted[i].IsAlive) alive++; else sEvicted.RemoveAt(i); }
            sC["mhEvictLeft"] = alive;
            if (alive > 0 && sLines.Allow("evict-left")) Say("atlas:fd evict-left " + alive + " evicted object(s) still referenced");
        }

        public class FarDescTask : Task
        {
            public bool Running = true;
            public override void Simulate()
            {
                long nextHour = SimClock.CurrentTicks + FarDescCore.kTicksPerHour;  // not before Sims are instantiated after a load
                while (Running)
                {
                    try
                    {
                        if (sSimGroup.Count > 0 && (sRestore || sStandDown != null || sEnable == 2)) RestoreStep();
                        else if (sLegacy.Count > 0) LegacyStep();
                        long now = SimClock.CurrentTicks;
                        if (now >= nextHour)
                        {
                            nextHour = now + FarDescCore.kTicksPerHour;
                            Shadow();
                            CheckEvicted();
                            if (sEnable == 1 && sStandDown == null && !sRestore && NraasSp()) StandDown("nraas-storyprogression (loaded after boot): stored groups load back");
                            if (sEnable == 1 && sStandDown == null && !sRestore) AutoEvict();
                        }
                    }
                    catch (Exception e) { Error("task", e); }
                    Simulator.Sleep(30);
                }
                Simulator.DestroyObject(ObjectId);
            }
        }

        // MovesPerTick groups per hourly pass; a fresh R pass before every move (an earlier move may change R)
        static void AutoEvict()
        {
            for (int done = 0, tries = 0; done < sPerTick && tries < sPerTick + 8; tries++)
            {
                Pass p = Compute();
                if (p == null || p.Groups == 0) return;
                bool moved = false;
                for (int g = 0; g < p.Groups; g++)
                {
                    ulong gid; int rc = Evict(p, g, out gid);
                    if (rc == FarDescCore.kOk) { done++; moved = true; break; }
                    Inc("mhEvictRefused"); Refuse("evict", rc, "group " + g);
                    if (rc >= FarDescCore.kGOff && rc < FarDescCore.kMExport) return;  // gate closed: stop this pass
                }
                if (!moved) return;
            }
        }

        // ---- harness ----

        public static Dictionary<string, object> State()
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            r["on"] = sEnable >= 1 && sStandDown == null; r["enable"] = sEnable; r["mode"] = Mode(); r["standDown"] = sStandDown ?? "";
            r["damaged"] = sDamaged; r["hooks"] = sHooksOk + "/" + sHooksAll; r["pickSitesHooked"] = kPickSites.Length - Unhooked(); r["pickSites"] = kPickSites.Length;
            r["key"] = sKey ?? ""; r["lastPass"] = sLastPass; r["gate"] = FarDescCore.Reason(Gate(false)); r["selfCheck"] = sSelfCheck;
            foreach (KeyValuePair<string, long> kv in sC) r[kv.Key] = kv.Value;
            r["errors"] = sC.ContainsKey("mhErrors") ? sC["mhErrors"] : 0;
            return r;
        }

        // Test mode (Enable=3): evict the first far group of a fresh pass; the group id as hex, or the reason refused.
        public static string TestEvict()
        {
            if (sEnable != 3) return "refused: Enable=3 only";
            Pass p = Compute();
            if (p == null) return "refused: unknown scope";
            if (p.Groups == 0) return "refused: no far group (" + Shadow() + ")";
            for (int g = 0; g < p.Groups; g++)
            {
                ulong gid; int rc = Evict(p, g, out gid);
                if (rc == FarDescCore.kOk) return gid.ToString("x16");
                Inc("mhEvictRefused"); Refuse("test evict group " + g, rc, null);
                if (rc >= FarDescCore.kGOff && rc < FarDescCore.kMExport) return "refused: " + FarDescCore.Reason(rc);
            }
            return "refused: every group refused (atlas.log)";
        }

        // Test mode: loads every stored group back (by-id path is exercised by TestFind); the count or -reason
        public static int TestMaterialise()
        {
            if (sEnable != 3) return -FarDescCore.kGOff;
            List<ulong> groups = new List<ulong>();
            foreach (ulong g in sSimGroup.Values) if (!groups.Contains(g)) groups.Add(g);
            int n = 0;
            foreach (ulong g in groups) { int rc = Materialise(g, "test"); if (rc == FarDescCore.kOk) n++; else return -rc; }
            return n;
        }

        // Test mode: SimDescription.Find of the first stored Sim (the by-id miss path); its id as hex or "null"
        public static string TestFind()
        {
            if (sEnable != 3) return "refused: Enable=3 only";
            foreach (ulong id in sSimGroup.Keys) { SimDescription d = SimDescription.Find(id); return d != null ? d.SimDescriptionId.ToString("x16") : "null"; }
            return "refused: nothing stored";
        }

        // test cleanup: every store folder deleted (native), the index dropped
        public static int TestClean()
        {
            if (!AtlasNative.Has(AtlasNative.kFarDesc)) return -1; // never call a missing internal call (icall-guard-check)
            if (sEnable < 1) return -1;
            IndexReset();
            try { return FarDescNative.Clean(); } catch (Exception) { return -1; }
        }
    }

    // Swapped bodies (FreezeSwap): the hook calls EA's body through the stub; a miss asks the store.
    public static class FdHooks
    {
        public static SimDescription FindHook(ulong id) { return FindOrig(id) ?? FarDesc.FindMiss(id); }
        public static SimDescription FindOrig(ulong id) { return null; }  // stub: receives EA's body
        public static Household HouseholdFindHook(ulong id) { return HouseholdFindOrig(id) ?? FarDesc.HouseholdFindMiss(id); }
        public static Household HouseholdFindOrig(ulong id) { return null; }  // stub: receives EA's body
        public static MiniSimDescription MiniFindHook(ulong id) { return MiniFindOrig(id) ?? FarDesc.MiniFindMiss(id); }
        public static MiniSimDescription MiniFindOrig(ulong id) { return null; }  // stub: receives EA's body
    }
}
