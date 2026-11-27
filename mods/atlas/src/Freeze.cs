// Frozen left-behind Sim, build FZ-1 (docs/022 §11.2-§11.3, sims3-modernization docs/361 §2.4). A household Sim left
// behind in a region world keeps its home copy in the running main world; while held, that copy must not advance, and
// at release everything it would have lived through comes back as if the world had stood still for it. Behind
// atlas.ini [Regions] FreezeLeftBehind=1 (default 0: nothing is swapped, every command is refused).
//
// The hold table of §11.3, one place each:
//   pump            Autonomy.Update returns at once for a held Sim (both callers); at release the pump stamp and the
//                   update task's stamp move by H (field list)
//   alarms          every global timer whose owner or callback target links to the Sim is taken off the queue (it stays
//                   in EA's handle and owner maps, so EA can still cancel it); at release it goes back with rule R
//                   (FreezeCore.NewDeadline): whole periods, + H, or + H in whole days for the closed H5 callback list.
//                   A timer EA cancelled while held is dropped.
//   aging           the aging state leaves the aging manager's list (the saved flag is untouched); at release it goes
//                   back at its index, no cancel: its alarms are held timers like the rest and come back by rule R.
//                   After a load (EA and NRaas Overwatch put it back) the hold is applied again 1 sim-minute after the
//                   load finished, and an hourly check takes it off again if anything re-added it
//   static lists    School field trip list and graduation map: the Sim is dropped (statics are not saved; vanilla result)
//   decay           Relationship.DecayAll runs with the held Sims' pairs out of its tables; pair times move by H at release
//   actors          Household.Members.GetActorsOfType leaves held Sims out (85 walk sites)
//   descriptions    16 read-only methods of H2's 21 sites (PostTravelingFixUp writes and disposes descriptions and is left out; the 3
//                   player-action sites are not named in §11.3) run with the held Sims out of their household's description
//                   lists, put back at the same index after unless the call moved the Sim to another household
//   listeners       EventListener.DoesEventApply answers false for a listener whose delegate target, or the listener
//                   itself, links to a held Sim, except the integrity events (FreezeCore.kIntegrityEvents)
//   stored times    96 fields by list (FreezeCore.kFields) on the Sim's and description's object graph, + H or whole days
//   saves           the shared SaveBracket (order 20) around LoadSaveManager.SaveGame and SaveTravel, and a swap of
//                   DownloadContent.ExportHousehold (X1): every hold is released before and applied again after, so a
//                   save or export holds a plain Sim and nothing of the hold
//   selected Sim    checked live: the pump runs for the selected Sim, and selecting a held Sim (kEventSimSelected, and
//                   the hourly check) releases it
//
// Household rule (docs/030 G-633, 2026-11-27): a household Sim is never frozen or held (it never counts as unseen, even
// off screen; [Experimental] HouseholdToo cannot lift a freeze), and multi-window gives every household location its own
// live window, so the left-behind design has no target. Hold refuses every Sim Scope.HouseholdExempt names (household,
// selectable, selected, unknown scope). A non-household FZ-1 (far NPCs outside every window) is not reviewed (docs/042
// §15), so FreezeLeftBehind=1 stands down with a logged reason (kStandDown): nothing swapped, every hold refused "off",
// and the frozen park (Park.Boot runs only with FZ-1 on) stays off with it. All guards act on the held set only. NRaas StoryProgression loaded = stand down (nothing swapped, every hold refused),
// §11.3 NRaas table.
//
// Log (atlas.log, tag atlas:freeze): one startup line with version, switches and hooks; one line per refused hook, per
// hold, per release (counts: alarms by rule, fields, pairs, guard hits), per save bracket, per refusal and per error with
// its step. Per-item lines only with [Regions] Verbose=1, first 5 per kind then counted. Status(): all counters.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;
using Sims3.Gameplay.Abstracts;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.ActorSystems;
using Sims3.Gameplay.Autonomy;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Careers;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.EventSystem;
using Sims3.Gameplay.Socializing;
using Sims3.Gameplay.Utilities;
using Sims3.SimIFace;
using Sims3.SimIFace.CAS;

namespace Atlas
{
    // Registered by atlas.asi (freeze.cpp) only with [Regions] FreezeLeftBehind=1.
    public static class FreezeNative
    {
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Switch(string name);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Log(string line);
    }

    public static class Freeze
    {
        public const string kVersion = "0.2.2-fz3";   // fz3: household exemption, stood down (G-633)
        // why FreezeLeftBehind=1 does not switch FZ-1 on (null = it may); docs/042 §15 lists what a non-household FZ-1 needs
        internal static readonly string kStandDown = "household holds retired by the household rule (G-633); a non-household FZ-1 is not reviewed (docs/042 §15)";
        const BindingFlags kInst = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;
        const BindingFlags kStat = BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;

        static bool sOn, sBooted, sVerbose;
        static int sHooksOk, sHooksAll;
        internal static int sHeldCount;   // the guards' fast path: 0 = nothing held, every hook passes straight through
        static readonly Dictionary<ulong, Held> sHeld = new Dictionary<ulong, Held>();
        static readonly List<ulong> sReholdAfterLoad = new List<ulong>();
        static string sReholdKey;  // save file + world of sReholdAfterLoad; a load of another save or world clears the list
        static readonly FreezeCore.Limiter sLines = new FreezeCore.Limiter(5);
        static bool sInSave;
        static string sResult, sCommand;

        // counters (Status, and the release line's guard hits)
        internal static int cPump, cActors, cDesc, cListener, cDecay, cHolds, cReleases, cRefused, cErrors, cSaveRelease,
            cSaveRehold, cAgingReadd, cAgingDue, cLoadRehold, cAlarmDropped, cOneShotR2, cChecksPass, cChecksFail, cUnhideSkip, cHookErrors,
            cReleaseFail, cSelectedRelease, cLoadCleared, cGoneDropped, cDiedReleased;
        static string sBracket = "not registered";

        class Seg { public long H, Now; }
        class HeldTimer { public object T; public long Deadline, Period; public int Rule; public string Name; }
        class Held
        {
            public SimDescription Desc; public ulong Id; public long Start;
            public List<HeldTimer> Timers = new List<HeldTimer>();
            public object Aging; public int AgingIndex = -1;
            public Dictionary<string, Item> Pre, Stamps; public List<Seg> Segs = new List<Seg>();
            public long AutoReleaseAt;  // 0 = none
            public int Pump0, Actors0, Desc0, Listener0, Decay0;
            public long RelNow, RelH; public string Why; public bool AgingDone, FieldsDone;  // release steps (ReleaseSteps)
        }

        // ---- boot ----

        public static void Boot()
        {
            if (sBooted) return;
            int on, verbose;
            // not known yet (docs/031 §16.2): BootLate runs once freeze and place are decided; placement registers after freeze
            if (!AtlasNative.Decided("freeze", AtlasNative.kFreeze, BootLate) || !AtlasNative.Decided("place", AtlasNative.kPlace, BootLate)) return;
            if (!AtlasNative.Has(AtlasNative.kFreeze)) { sBooted = true; return; } // decided off: never call a missing internal call (AtlasNative.cs)
            try { on = FreezeNative.Switch("FreezeLeftBehind"); verbose = FreezeNative.Switch("Verbose"); }
            catch (Exception) { return; }  // calls not registered: switch off, or the asi not there (yet); retried at app start
            sBooted = true;
            if (on != 1) return;
            if (kStandDown != null) { Say("atlas:freeze stood-down " + kVersion + " (FreezeLeftBehind=1): " + kStandDown + "; nothing swapped, every hold refused, frozen park off"); return; }
            sVerbose = verbose == 1;
            int checks = SelfCheck();
            bool nraas = NraasSp();
            sOn = checks > 0 && !nraas;  // NRaas StoryProgression loaded: stand down, nothing is swapped
            if (sOn)
            {
                ApplyHooks();
                sBracket = SaveBracket.Register("freeze", 20, delegate(string kind, bool travelling) { return Freeze.SaveBeginBoxed(kind); },
                    delegate(object t, string kind, uint r) { Freeze.SaveEndBoxed(t, kind, r); }) ?? "ok";
            }
            World.OnWorldLoadFinishedEventHandler += delegate { string e = ReadyCore.Guard("freeze load", delegate { OnLoadFinished(); }); if (e != null) AtlasNative.Say("atlas:freeze " + e); }; // in a try: docs/052 §4.1
            World.OnWorldQuitEventHandler += delegate { string e = ReadyCore.Guard("freeze quit", delegate { OnQuit(); }); if (e != null) AtlasNative.Say("atlas:freeze " + e); };
            Say("atlas:freeze on " + kVersion + " (FreezeLeftBehind=1, Verbose=" + verbose + "), hooks " + sHooksOk + "/" + sHooksAll + ", save bracket " + sBracket
                + ", self-check " + (checks > 0 ? "PASS (" + checks + " checks)" : "FAIL") + ", fields " + Rows().Count + ", pair fields " + FreezeCore.kPairFields.Length
                + ", hour-of-day callbacks " + FreezeCore.kHourOfDayCallbacks.Length + ", nraas storyprogression " + (nraas ? "loaded (stand down, no swaps)" : "absent"));
            if (sOn) Park.Boot(verbose);  // [Regions] FrozenPark (Park.cs): its swaps go in here too, still at tuning time
        }

        // late registration of the native calls: the tuning loader may run before atlas.asi registered them
        public static void BootLate() { if (!sBooted) Boot(); }

        internal static void Say(string line) { if (AtlasNative.Has(AtlasNative.kFreeze)) { try { FreezeNative.Log(line); } catch (Exception) { } } }
        static void Verbose(string kind, string line) { if (sVerbose && sLines.Allow(kind)) Say("atlas:freeze v " + kind + " " + line); }
        static void Error(string step, ulong id, Exception e)
        {
            cErrors++;
            if (sLines.Allow("error " + step)) Say("atlas:freeze ERROR step " + step + " sim " + id + ": " + e.GetType().Name + ": " + e.Message);
        }

        // ---- hooks ----

        static void Hook(Type target, string method, Type[] args, Type hook, string repl, string stub)
        {
            sHooksAll++;
            string why = FreezeSwap.Patch(target, method, args, hook, repl, stub);
            if (why == null) { sHooksOk++; return; }
            Say("atlas:freeze hook-refused " + (target != null ? target.Name : "?") + "." + method + ": " + why);
        }

        static Type G(string name) { return typeof(Sim).Assembly.GetType(name); }

        static void ApplyHooks()
        {
            Hook(typeof(Autonomy), "Update", Type.EmptyTypes, typeof(FzAutonomyHook), "UpdateHook", "UpdateOrig");
            Hook(typeof(Relationship), "DecayAll", Type.EmptyTypes, typeof(FzStaticHooks), "DecayHook", "DecayOrig");
            Hook(typeof(Household.Members), "GetActorsOfType", new Type[] { typeof(CASAGSAvailabilityFlags) }, typeof(FzMembersHook), "ActorsHook", "ActorsOrig");
            Hook(typeof(EventListener), "DoesEventApply", new Type[] { typeof(Event) }, typeof(FzListenerHook), "ApplyHook", "ApplyOrig");
            // saves go through the shared SaveBracket (Boot); a household export (Bin, edit town; X1) is bracketed the same way here
            Hook(typeof(Sims3.SimIFace.CustomContent.DownloadContent), "ExportHousehold", new Type[] { typeof(string), typeof(Sims3.SimIFace.CustomContent.IMetaTagExporter) }, typeof(FzStaticHooks), "ExportHook", "ExportOrig");
            // H2 description-list sites (P-d), read-only ones only (none of them changes household membership; PostTravelingFixUp
            // does and is left out: a travel goes through the save and export brackets instead): the method runs with held
            // Sims out of their household's lists
            Hook(G("Sims3.Gameplay.ActorSystems.AlienUtils"), "AlienVisitationCallBack", Type.EmptyTypes, typeof(FzStaticHooks), "AlienHook", "AlienOrig");
            Hook(typeof(Household.ReportCardHelper), "ReportCardArrives", Type.EmptyTypes, typeof(FzInstanceHooks), "VoidHook0", "VoidOrig0");
            Hook(typeof(Household), "OneDayPassedUniversityUpdates", Type.EmptyTypes, typeof(FzInstanceHooks), "VoidHook1", "VoidOrig1");
            Hook(G("Sims3.Gameplay.ObjectComponents.MaintenanceComponent"), "DoesActiveHouseholdHaveFirefighterWithJobOnLot", Type.EmptyTypes, typeof(FzInstanceHooks), "BoolHook0", "BoolOrig0");
            Hook(G("Sims3.Gameplay.Passport.Passport"), "HouseholdSimDied", new Type[] { typeof(SimDescription) }, typeof(FzStaticHooks), "PassportDiedHook", "PassportDiedOrig");
            Hook(G("Sims3.Gameplay.Rewards.LifeEventRewards"), "ShowLoadingRewardsCallback", Type.EmptyTypes, typeof(FzStaticHooks), "RewardsHook", "RewardsOrig");
            Type protest = G("Sims3.Gameplay.Situations.ImprovedProtestSituation");
            Hook(protest, "GiveLifetimeHappiness", Type.EmptyTypes, typeof(FzInstanceHooks), "VoidHook2", "VoidOrig2");
            Hook(protest, "GiveRaises", Type.EmptyTypes, typeof(FzInstanceHooks), "VoidHook3", "VoidOrig3");
            Hook(protest, "AffectSkills", Type.EmptyTypes, typeof(FzInstanceHooks), "VoidHook4", "VoidOrig4");
            Hook(protest, "AffectAcademics", Type.EmptyTypes, typeof(FzInstanceHooks), "VoidHook5", "VoidOrig5");
            Type party = G("Sims3.Gameplay.Situations.NpcParty");
            Hook(party, "GetCandidateHosts", new Type[] { typeof(Sims3.Gameplay.Situations.Party.PartyType) }, typeof(FzStaticHooks), "HostsHook", "HostsOrig");
            Hook(party, "GetGuestFromActiveHousehold", new Type[] { typeof(SimDescription), typeof(Sims3.Gameplay.Situations.Party.PartyType) }, typeof(FzStaticHooks), "GuestHook", "GuestOrig");
            Type prom = G("Sims3.Gameplay.Situations.PromSituation");
            Hook(prom, "OnPushDatesToActiveHousehold", Type.EmptyTypes, typeof(FzInstanceHooks), "VoidHook6", "VoidOrig6");
            Hook(prom, "HasTeensInActiveHousehold", Type.EmptyTypes, typeof(FzStaticHooks), "TeensHook", "TeensOrig");
            Hook(typeof(RomanceVisibilityState), "DoReputationTracking", Type.EmptyTypes, typeof(FzStaticHooks), "ReputationHook", "ReputationOrig");
            Hook(G("Sims3.Gameplay.TimeTravel.FutureDescendantService"), "BuildDescendantHouseholdSpecs", Type.EmptyTypes, typeof(FzInstanceHooks), "VoidHook7", "VoidOrig7");
        }

        // ---- guard predicates (called from the hooks; cheap when nothing is held) ----

        internal static bool IsHeld(SimDescription d) { return d != null && sHeld.ContainsKey(d.SimDescriptionId); }
        internal static bool IsHeldSim(Sim s) { return s != null && IsHeld(s.SimDescription); }

        // P-d: held members leave their household's description lists for one call (FreezeCore.Hide), back at their index after
        internal static FreezeCore.HideToken Hide()
        {
            if (sHeldCount == 0) return null;
            List<IList> lists = new List<IList>(); List<object> items = new List<object>();
            foreach (Held h in sHeld.Values)
            {
                Household hh = h.Desc.Household;
                if (hh == null || hh.CurrentMembers == null) continue;
                lists.Add(hh.CurrentMembers.AllSimDescriptionList); lists.Add(hh.CurrentMembers.SimDescriptionList); lists.Add(hh.CurrentMembers.PetSimDescriptionList);
                items.Add(h.Desc);
            }
            FreezeCore.HideToken t = FreezeCore.Hide(lists, items);
            if (t.Lists.Count > 0) cDesc++;
            return t;
        }

        static bool StillOwns(IList l, object item)
        {
            SimDescription d = item as SimDescription;
            Household hh = d != null ? d.Household : null;
            if (hh == null || hh.CurrentMembers == null) return false;
            return ReferenceEquals(l, hh.CurrentMembers.AllSimDescriptionList) || ReferenceEquals(l, hh.CurrentMembers.SimDescriptionList) || ReferenceEquals(l, hh.CurrentMembers.PetSimDescriptionList);
        }
        static readonly FreezeCore.Owns sStillOwns = StillOwns;

        internal static void Unhide(FreezeCore.HideToken t)
        {
            int skipped = FreezeCore.Unhide(t, sStillOwns);
            if (skipped == 0) return;
            cUnhideSkip += skipped;
            if (sLines.Allow("unhide-skip")) Say("atlas:freeze unhide-skip " + skipped + ": the call moved a held Sim out of its household, not put back");
        }

        // Does this object belong to a held Sim? Owner only (FreezeCore.Owner): Sim and description by identity; world
        // objects, households, lots and relationships never; helper objects by their owner fields (Occupation.OwnerDescription,
        // AgingState.SimDescription, Opportunity.Actor, a closure's this, ...) and owned containers (occupation, occult) up to
        // depth 3. A second-party field (Boss, coworkers, SimDescriptionB, a target) never links. Field lists cached per type.
        static readonly Dictionary<Type, FieldInfo[]> sLinkFields = new Dictionary<Type, FieldInfo[]>();
        static readonly Dictionary<object, ulong> sLinkCache = new Dictionary<object, ulong>(new RefEq());
        const int kLinkCacheMax = 4096;  // the cache is dropped whole past this (and at every hold and release)
        class RefEq : IEqualityComparer<object>
        {
            public new bool Equals(object a, object b) { return ReferenceEquals(a, b); }
            public int GetHashCode(object o) { return RuntimeHelpers.GetHashCode(o); }
        }

        static bool Terminal(object o, out ulong id)
        {
            id = 0;
            Sim s = o as Sim;
            if (s != null) { if (IsHeldSim(s)) id = s.SimDescription.SimDescriptionId; return true; }
            SimDescription d = o as SimDescription;
            if (d != null) { if (IsHeld(d)) id = d.SimDescriptionId; return true; }
            return o is GameObject || o is Household || o is Lot || o is Relationship;
        }
        static bool FollowType(Type t) { return typeof(Occupation).IsAssignableFrom(t) || typeof(OccultBaseClass).IsAssignableFrom(t); }
        static readonly FreezeCore.Ident sTerminal = Terminal;
        static readonly FreezeCore.Follow sFollow = FollowType;

        internal static ulong LinkedHeld(object o)
        {
            if (o == null || sHeldCount == 0) return 0;
            ulong id;
            if (sLinkCache.TryGetValue(o, out id)) return id;
            id = FreezeCore.Owner(o, sTerminal, sFollow, sLinkFields, 0);
            if (sLinkCache.Count >= kLinkCacheMax) sLinkCache.Clear();
            sLinkCache[o] = id;
            return id;
        }

        static Dictionary<EventTypeId, bool> sIntegrity;
        internal static bool ListenerHeld(EventListener l, Event e)
        {
            if (sIntegrity != null && e != null && sIntegrity.ContainsKey(e.Id)) return false;
            DelegateListener dl = l as DelegateListener;
            object owner = dl != null && dl.Delegate != null ? dl.Delegate.Target : null;
            ulong id = owner != null ? LinkedHeld(owner) : 0;
            if (id == 0) id = LinkedHeld(l);
            if (id == 0) return false;
            cListener++;
            Verbose("listener", "sim " + id + " event " + (e != null ? e.Id.ToString() : "?") + " handler " + (dl != null && dl.Delegate != null ? dl.Delegate.Method.DeclaringType.Name + "." + dl.Delegate.Method.Name : l.GetType().Name));
            return true;
        }

        // ---- alarms (global manager; Sim-owned and description-owned alarms go there, §11.2 M1) ----

        static FieldInfo fQueue, fTimers, fTimerDeadline, fTimerCallback, fTimerRepeatLen, fTimerHandle, fTimerOwner;
        static PropertyInfo pTimerRepeating, pTimerUnit, pTimerCleared, pQueueCount, pQueueItem;
        static MethodInfo mQueueRemoveAt, mQueueAdd;

        static bool AlarmReflect()
        {
            if (fQueue != null) return true;
            Type am = typeof(AlarmManager), tt = am.GetNestedType("Timer", BindingFlags.NonPublic);
            fQueue = am.GetField("mTimerQueue", kInst); fTimers = am.GetField("mTimers", kInst);
            if (tt == null || fQueue == null || fTimers == null) throw new MissingFieldException("AlarmManager timer queue layout");
            fTimerDeadline = tt.GetField("AlarmDateAndTime"); fTimerCallback = tt.GetField("CallBack"); fTimerRepeatLen = tt.GetField("RepeatLength");
            fTimerHandle = tt.GetField("Handle"); fTimerOwner = tt.GetField("ObjectRef");
            pTimerRepeating = tt.GetProperty("Repeating"); pTimerUnit = tt.GetProperty("UnitOfTime"); pTimerCleared = tt.GetProperty("Cleared");
            Type q = fQueue.FieldType;
            pQueueCount = q.GetProperty("Count"); pQueueItem = q.GetProperty("Item"); mQueueRemoveAt = q.GetMethod("RemoveAt"); mQueueAdd = q.GetMethod("Add", new Type[] { typeof(long), typeof(object) }); // not-swapped: q is Sims3.Collections.PriorityQueue (mTimerQueue field type), no ts3fixes swap on it
            if (fTimerDeadline == null || fTimerCallback == null || pQueueCount == null || pQueueItem == null || mQueueRemoveAt == null || mQueueAdd == null)
                { fQueue = null; throw new MissingFieldException("AlarmManager timer layout"); }
            return true;
        }

        static string CallbackName(Delegate cb) { return cb == null ? "null" : cb.Method.DeclaringType.Name + "." + cb.Method.Name; }

        // the timers of one held Sim now on the global queue (owner or callback target linked to it)
        static List<object> TimersOf(ulong id)
        {
            List<object> r = new List<object>();
            object q = fQueue.GetValue(AlarmManager.Global);
            int n = (int)pQueueCount.GetValue(q, null);
            for (int i = 0; i < n; i++)
            {
                object t = pQueueItem.GetValue(q, new object[] { i });
                if (t == null || (bool)pTimerCleared.GetValue(t, null)) continue;
                Delegate cb = (Delegate)fTimerCallback.GetValue(t);
                if (cb == null) continue;
                if (LinkedHeld(fTimerOwner.GetValue(t)) == id || (cb.Target != null && LinkedHeld(cb.Target) == id)) r.Add(t);
            }
            return r;
        }

        static long Deadline(object t) { return ((DateAndTime)fTimerDeadline.GetValue(t)).Ticks; }
        static void SetDeadline(object t, long ticks) { DateAndTime d = (DateAndTime)fTimerDeadline.GetValue(t); d.Ticks = ticks; fTimerDeadline.SetValue(t, d); }
        static long Period(object t) { return (bool)pTimerRepeating.GetValue(t, null) ? SimClock.ConvertToTicks((float)fTimerRepeatLen.GetValue(t), (TimeUnit)pTimerUnit.GetValue(t, null)) : 0; }

        static void QueueRemove(object t)
        {
            object q = fQueue.GetValue(AlarmManager.Global);
            int n = (int)pQueueCount.GetValue(q, null);
            for (int i = 0; i < n; i++)
                if (ReferenceEquals(pQueueItem.GetValue(q, new object[] { i }), t)) { mQueueRemoveAt.Invoke(q, new object[] { i }); return; }
        }

        static bool StillRegistered(object t)
        {
            if ((bool)pTimerCleared.GetValue(t, null)) return false;
            IList l = ((IDictionary)fTimers.GetValue(AlarmManager.Global))[fTimerHandle.GetValue(t)] as IList;
            return l != null && l.Contains(t);
        }

        static HeldTimer Describe(object t)
        {
            HeldTimer h = new HeldTimer();
            Delegate cb = (Delegate)fTimerCallback.GetValue(t);
            h.T = t; h.Deadline = Deadline(t); h.Period = Period(t); h.Name = CallbackName(cb);
            h.Rule = FreezeCore.Classify((bool)pTimerRepeating.GetValue(t, null), h.Period, cb != null && FreezeCore.IsHourOfDay(cb.Method.DeclaringType.Name, cb.Method.Name));
            return h;
        }

        // ---- aging (§11.2 row 5) ----

        static FieldInfo fAgingStates;
        static IList AgingList()
        {
            if (fAgingStates == null) fAgingStates = typeof(AgingManager).GetField("AgingStates", kInst);
            return AgingManager.Singleton != null && fAgingStates != null ? fAgingStates.GetValue(AgingManager.Singleton) as IList : null;
        }

        static void AgingOff(Held h)
        {
            IList l = AgingList();
            object st = h.Desc.AgingState;
            if (l == null || st == null) return;
            int i = l.IndexOf(st);
            if (i < 0) return;
            l.RemoveAt(i);
            h.Aging = st; h.AgingIndex = i;
        }

        static void AgingBack(Held h)
        {
            IList l = AgingList();
            if (l == null || h.Aging == null) return;
            if (!l.Contains(h.Aging)) l.Insert(Math.Min(h.AgingIndex, l.Count), h.Aging);  // no cancel: its alarms came back by rule R
            h.Aging = null; h.AgingIndex = -1;
        }

        // hourly: anything that put a held Sim back on the aging list (EA's load re-add, NRaas CleanupAging) is undone
        static void HourlyCheck()
        {
            try { DropGone(); } catch (Exception e) { Error("hourly gone", 0, e); }
            try { ReleaseSelected(); } catch (Exception e) { Error("hourly selected", 0, e); }
            try { if (sRelPending.Count > 0) RetryPending(); } catch (Exception e) { Error("hourly retry", 0, e); }
            IList l = AgingList();
            if (l == null) return;
            foreach (Held h in sHeld.Values)
            {
                object st = h.Desc.AgingState;
                if (st == null || !l.Contains(st)) continue;
                cAgingReadd++;
                if (sLines.Allow("aging-readd")) Say("atlas:freeze aging-readd sim " + h.Id + ": back on the aging list while held, taken off again");
                int i = l.IndexOf(st); l.RemoveAt(i);
                if (h.Aging == null) { h.Aging = st; h.AgingIndex = i; }
            }
        }

        // docs/031 §7 leak rule: a held Sim whose description was disposed (deleted) is dropped without a release (nothing
        // of it is left to put back); one that died is released, so EA's death handling sees its timers and aging again.
        static void DropGone()
        {
            if (sHeldCount == 0) return;
            foreach (Held h in new List<Held>(sHeld.Values))
            {
                if (h.Desc == null || !h.Desc.IsValidDescription)
                {
                    sHeld.Remove(h.Id); sHeldCount = sHeld.Count; sLinkCache.Clear(); sRelPending.Remove(h.Id); cGoneDropped++;
                    Say("atlas:freeze gone-dropped sim " + h.Id + ": description disposed while held, hold dropped (no release)");
                    Park.Drop(h.Id, "description disposed while held");
                }
                else if (h.Desc.IsDead) { cDiedReleased++; Say(FinalRelease(h.Id, "died")); }
            }
        }

        // ---- static lists (L-s) ----

        static int DropStatics(SimDescription d)
        {
            int n = 0;
            FieldInfo trip = typeof(School).GetField("sFieldTripSimDescription", kStat), grad = typeof(School).GetField("sGraduatingSims", kStat);
            IList l = trip != null ? trip.GetValue(null) as IList : null;
            if (l != null && l.Contains(d)) { l.Remove(d); n++; }
            IDictionary g = grad != null ? grad.GetValue(null) as IDictionary : null;
            if (g != null && g.Contains(d)) { g.Remove(d); n++; }
            return n;
        }

        // ---- stored times (H3) ----

        static List<FreezeCore.FieldRow> sRows;
        static List<FreezeCore.FieldRow> Rows() { if (sRows == null) sRows = FreezeCore.Parse(FreezeCore.kFields); return sRows; }
        static Dictionary<string, List<FreezeCore.FieldRow>> sRowsByType;
        static Dictionary<string, bool> sWalkTypes;

        static void RowsIndex()
        {
            if (sRowsByType != null) return;
            sRowsByType = new Dictionary<string, List<FreezeCore.FieldRow>>();
            sWalkTypes = new Dictionary<string, bool>();
            foreach (FreezeCore.FieldRow r in Rows())
            {
                List<FreezeCore.FieldRow> l;
                if (!sRowsByType.TryGetValue(r.Type, out l)) sRowsByType[r.Type] = l = new List<FreezeCore.FieldRow>();
                l.Add(r); sWalkTypes[r.Type] = true;
            }
            // managers and bases the walk passes through to reach the listed types (none of them is a world object)
            string[] pass = { "BuffManager", "OccultManager", "SkillManager", "CareerManager", "OpportunityManager", "TraitManager", "SocialComponent",
                "LookAtManager", "SimRoutingComponent", "Autonomy", "HealthManager", "LifeEventManager", "PetManager", "CelebrityManager",
                "DreamsAndPromisesManager", "SleepDreamManager", "Pregnancy", "Punishment", "GenericManager`3", "GenericManager`2", "Skill",
                "Occupation", "Career", "Job", "OccultBaseClass", "BuffInstance", "ActiveNodeBase", "Opportunity", "JobCreationSpec",
                "Celebrity", "TraitFunctions", "OpportunityHistory", "DaycareChildManager", "DaycareChildMonitor", "InteractionQueue" };
            foreach (string p in pass) sWalkTypes[p] = true;
        }

        static bool Walkable(Type t)
        {
            for (Type c = t; c != null && c != typeof(object); c = c.BaseType) if (sWalkTypes.ContainsKey(c.Name)) return true;
            return false;
        }

        // one stored time found by the walk; Box is the boxed struct when the field sits in a struct element
        internal class Item { public char Kind; public bool Days; public long L; public float F; public string S; public int Rule; public long Period; }

        // Visits the held Sim's object graph (its Sim, description, update task) and calls act on every listed field.
        // act gets (key, holder, field, row). Keys are "Type.field#n" in walk order.
        delegate void FieldAct(string key, object holder, FieldInfo f, FreezeCore.FieldRow row);

        static void Walk(Held h, FieldAct act)
        {
            RowsIndex();
            Dictionary<object, bool> seen = new Dictionary<object, bool>(new RefEq());
            Dictionary<string, int> ord = new Dictionary<string, int>();
            Sim sim = h.Desc.CreatedSim;
            List<object> roots = new List<object>();
            if (sim != null)
            {
                roots.Add(sim);
                FieldInfo fu = typeof(Sim).GetField("mSimUpdateId", kInst);
                object task = fu != null ? Simulator.GetTask((ObjectGuid)fu.GetValue(sim)) : null;
                if (task != null) roots.Add(task);
            }
            roots.Add(h.Desc);
            foreach (object r in roots) Visit(r, h, act, seen, ord, 0, true);
        }

        static void Visit(object o, Held h, FieldAct act, Dictionary<object, bool> seen, Dictionary<string, int> ord, int depth, bool root)
        {
            if (o == null || depth > 8) return;
            Type t = o.GetType();
            if (!t.IsValueType)
            {
                if (seen.ContainsKey(o)) return;
                seen[o] = true;
                if (!root && (o is Sim || o is SimDescription || o is GameObject || o is Household || o is Lot || o is Relationship)) return;
            }
            for (Type c = t; c != null && c != typeof(object); c = c.BaseType)
            {
                List<FreezeCore.FieldRow> rows;
                if (!sRowsByType.TryGetValue(c.Name, out rows)) continue;
                foreach (FreezeCore.FieldRow row in rows)
                {
                    FieldInfo f = c.GetField(row.Field, kInst | BindingFlags.DeclaredOnly);
                    if (f == null) { if (sLines.Allow("nofield " + c.Name + "." + row.Field)) Say("atlas:freeze field-missing " + c.Name + "." + row.Field); continue; }
                    string k = c.Name + "." + row.Field;
                    int n; ord.TryGetValue(k, out n); ord[k] = n + 1;
                    act(k + "#" + n, o, f, row);
                }
            }
            foreach (FieldInfo f in WalkFields(t))
            {
                object v;
                try { v = f.GetValue(o); } catch (Exception) { continue; }
                if (v == null) continue;
                if (v is IDictionary) { foreach (object e in new ArrayList(((IDictionary)v).Values)) VisitElement(e, h, act, seen, ord, depth); }
                else if (v is IList && !(v is Array && v.GetType().GetElementType().IsValueType))
                {
                    IList l = (IList)v;
                    for (int i = 0; i < l.Count; i++)
                    {
                        object e = l[i];
                        if (e == null) continue;
                        if (e.GetType().IsValueType) { if (Walkable(e.GetType())) { Visit(e, h, act, seen, ord, depth + 1, false); try { l[i] = e; } catch (Exception) { } } }
                        else VisitElement(e, h, act, seen, ord, depth);
                    }
                }
                else if (v.GetType().IsValueType) { if (Walkable(v.GetType())) { Visit(v, h, act, seen, ord, depth + 1, false); f.SetValue(o, v); } }
                else if (Walkable(v.GetType())) Visit(v, h, act, seen, ord, depth + 1, false);
            }
        }

        static void VisitElement(object e, Held h, FieldAct act, Dictionary<object, bool> seen, Dictionary<string, int> ord, int depth)
        {
            // shortcut: struct values inside dictionaries are not written back (none of the listed records is one, §11.3 H3 open item)
            if (e != null && !e.GetType().IsValueType && Walkable(e.GetType())) Visit(e, h, act, seen, ord, depth + 1, false);
        }

        static readonly Dictionary<Type, FieldInfo[]> sWalkFields = new Dictionary<Type, FieldInfo[]>();
        static FieldInfo[] WalkFields(Type t)
        {
            FieldInfo[] r;
            if (sWalkFields.TryGetValue(t, out r)) return r;
            List<FieldInfo> l = new List<FieldInfo>();
            for (Type c = t; c != null && c != typeof(object); c = c.BaseType)
                foreach (FieldInfo f in c.GetFields(kInst | BindingFlags.DeclaredOnly))
                {
                    Type ft = f.FieldType;
                    if (ft.IsPrimitive || ft.IsEnum || ft == typeof(string) || typeof(Delegate).IsAssignableFrom(ft) || ft == typeof(DateAndTime)) continue;
                    l.Add(f);
                }
            sWalkFields[t] = r = l.ToArray();
            return r;
        }

        static Item Read(object holder, FieldInfo f, FreezeCore.FieldRow row)
        {
            Item it = new Item(); it.Kind = row.Kind; it.Days = row.Days;
            object v = f.GetValue(holder);
            if (row.Kind == 'D') it.L = ((DateAndTime)v).Ticks;
            else if (row.Kind == 'T') it.L = (long)v;
            else it.F = (float)v;
            return it;
        }

        // Every listed stamp and pair time as it is now ("field/<Type.field#n>", "pair/<other id>/<Type.field>"). Taken at the
        // hold: at release only a stamp that still has its hold-time value moves. A stamp written while held (the update
        // task runs on: SimUpdate's own clock, look-ats) is already in the present and stays; counted as "written".
        static Dictionary<string, Item> Stamps(Held h)
        {
            Dictionary<string, Item> s = new Dictionary<string, Item>();
            Walk(h, delegate(string key, object holder, FieldInfo f, FreezeCore.FieldRow row) { s["field/" + key] = Read(holder, f, row); });
            ForEachPair(h, delegate(string key, object holder, FieldInfo f, FreezeCore.FieldRow row) { s[key] = Read(holder, f, row); });
            return s;
        }

        static bool Same(Item a, Item b) { return a.Kind == b.Kind && a.L == b.L && a.F.Equals(b.F); }

        static int ShiftFields(Held h, long hTicks, ref int days, ref int written)
        {
            int n = 0, d = 0, w = 0;
            FieldAct act = delegate(string key, object holder, FieldInfo f, FreezeCore.FieldRow row)
            {
                try
                {
                    string k = key.StartsWith("pair/") ? key : "field/" + key;
                    Item was;
                    if (h.Stamps == null || !h.Stamps.TryGetValue(k, out was) || !Same(was, Read(holder, f, row))) { w++; Verbose("written", "sim " + h.Id + " " + k); return; }
                    if (ShiftOne(holder, f, row.Kind, row.Days, hTicks)) { n++; if (row.Days) d++; Verbose("field", "sim " + h.Id + " " + k); }
                }
                catch (Exception e) { Error("shift " + key, h.Id, e); }
            };
            Walk(h, act);
            ForEachPair(h, act);
            days = d; written = w;
            return n;
        }

        static bool ShiftOne(object holder, FieldInfo f, char kind, bool days, long hTicks)
        {
            object v = f.GetValue(holder);
            if (kind == 'D')
            {
                DateAndTime t = (DateAndTime)v; long n = FreezeCore.ShiftTicks(t.Ticks, hTicks, days);
                if (n == t.Ticks) return false;
                t.Ticks = n; f.SetValue(holder, t); return true;
            }
            if (kind == 'T')
            {
                long o = (long)v, n = FreezeCore.ShiftTicks(o, hTicks, days);
                if (n == o) return false;
                f.SetValue(holder, n); return true;
            }
            float fo = (float)v, fn = FreezeCore.ShiftFloat(fo, kind, hTicks, days);
            if (fn == fo) return false;
            f.SetValue(holder, fn); return true;
        }

        static List<FreezeCore.FieldRow> sPairRows;
        // row 8: the listed times of every relationship of the held Sim (Relationship, its LTR and romance visibility state)
        static void ForEachPair(Held h, FieldAct act)
        {
            if (sPairRows == null) sPairRows = FreezeCore.Parse(FreezeCore.kPairFields);
            foreach (Relationship r in new List<Relationship>(Relationship.Get(h.Desc)))
            {
                SimDescription other = r.SimDescriptionA == h.Desc ? r.SimDescriptionB : r.SimDescriptionA;
                string k = "pair/" + (other != null ? other.SimDescriptionId : 0) + "/";
                foreach (object o in PairObjects(r))
                    foreach (FreezeCore.FieldRow row in sPairRows)
                    {
                        if (o.GetType().Name != row.Type) continue;
                        FieldInfo f = FindField(o.GetType(), row.Field);
                        if (f != null) act(k + row.Type + "." + row.Field, o, f, row);
                    }
            }
        }

        static readonly FieldInfo sRvs = typeof(Relationship).GetField("RomanceVisibilityState", kInst);
        static IEnumerable<object> PairObjects(Relationship r)
        {
            List<object> l = new List<object>();
            l.Add(r);
            if (r.LTR != null) l.Add(r.LTR);
            object rv = sRvs != null ? sRvs.GetValue(r) : null;  // internal field
            if (rv != null) l.Add(rv);
            return l;
        }

        static FieldInfo FindField(Type t, string name)
        {
            for (Type c = t; c != null; c = c.BaseType) { FieldInfo f = c.GetField(name, kInst | BindingFlags.DeclaredOnly); if (f != null) return f; }
            return null;
        }

        // ---- snapshot and check (the debug compare: motives, buffs, age, relationships, careers, alarms, stored times) ----

        static Dictionary<string, Item> Snap(Held h, List<object> timers)
        {
            Dictionary<string, Item> s = new Dictionary<string, Item>();
            SimDescription d = h.Desc;
            Sim sim = d.CreatedSim;
            Val(s, "age", d.Age.ToString());
            PropertyInfo py = d.AgingState != null ? d.AgingState.GetType().GetProperty("AgingYearsPassedSinceLastTransition", kInst) : null;
            if (py != null) ValF(s, "agingYears", (float)py.GetValue(d.AgingState, null));
            if (sim != null && sim.Motives != null)
            {
                IDictionary m = typeof(Motives).GetField("mMotives", kInst).GetValue(sim.Motives) as IDictionary;
                FieldInfo fv = typeof(Motive).GetField("mValue", kInst);
                if (m != null) foreach (DictionaryEntry e in m) if (e.Value != null) ValF(s, "motive/" + e.Key, (float)fv.GetValue(e.Value));
            }
            if (sim != null && sim.BuffManager != null)
                foreach (BuffInstance b in sim.BuffManager.List) ValF(s, "buff/" + b.Guid, b.mTimeoutCount);
            foreach (Relationship r in Relationship.Get(d))
            {
                SimDescription o = r.SimDescriptionA == d ? r.SimDescriptionB : r.SimDescriptionA;
                string k = "rel/" + (o != null ? o.SimDescriptionId : 0) + "/";
                ValF(s, k + "liking", r.LTR.Liking); Val(s, k + "ltr", r.LTR.CurrentLTR.ToString());
                if (r.STC != null) Prims(s, k + "stc/", r.STC);
            }
            if (d.Occupation != null) { Val(s, "job", d.Occupation.Guid + " level " + d.Occupation.Level); Prims(s, "job/", d.Occupation); }
            foreach (KeyValuePair<string, Item> kv in Stamps(h)) s[kv.Key] = kv.Value;
            Park.SnapInto(s, sim);  // FrozenPark=1: position, lot, hidden flags, footprint, pie menu, autonomy counter, queue, decay flags
            // alarms, the aging state's included (they come back by rule R like the rest): by callback name and rank of deadline
            List<HeldTimer> ts = new List<HeldTimer>();
            foreach (object t in timers) ts.Add(Describe(t));
            ts.Sort(delegate(HeldTimer a, HeldTimer b) { int c = string.CompareOrdinal(a.Name, b.Name); return c != 0 ? c : a.Deadline.CompareTo(b.Deadline); });
            Dictionary<string, int> ord = new Dictionary<string, int>();
            foreach (HeldTimer t in ts)
            {
                int n; ord.TryGetValue(t.Name, out n); ord[t.Name] = n + 1;
                Item it = new Item(); it.Kind = 'A'; it.L = t.Deadline; it.Rule = t.Rule; it.Period = t.Period;
                s["alarm/" + t.Name + "#" + n] = it;
            }
            return s;
        }

        static void Val(Dictionary<string, Item> s, string k, string v) { Item it = new Item(); it.Kind = 'V'; it.S = v; s[k] = it; }
        static void ValF(Dictionary<string, Item> s, string k, float v) { Item it = new Item(); it.Kind = 'F'; it.F = v; s[k] = it; }

        static void Prims(Dictionary<string, Item> s, string prefix, object o)
        {
            RowsIndex();
            for (Type c = o.GetType(); c != null && c != typeof(object); c = c.BaseType)
            {
                List<FreezeCore.FieldRow> rows; sRowsByType.TryGetValue(c.Name, out rows);
                foreach (FieldInfo f in c.GetFields(kInst | BindingFlags.DeclaredOnly))
                {
                    if (!(f.FieldType.IsPrimitive || f.FieldType.IsEnum)) continue;
                    bool listed = false;
                    if (rows != null) foreach (FreezeCore.FieldRow r in rows) if (r.Field == f.Name) listed = true;
                    if (listed) continue;  // stored times are compared by the shift rule
                    object v = f.GetValue(o);
                    if (v is float) ValF(s, prefix + c.Name + "." + f.Name, (float)v); else Val(s, prefix + c.Name + "." + f.Name, v.ToString());
                }
            }
        }

        // pre snapshot moved through every hold segment by the release rules, compared with post. Returns the diff lines.
        static List<string> Compare(Dictionary<string, Item> pre, Dictionary<string, Item> post, List<Seg> segs)
        {
            List<string> diffs = new List<string>();
            foreach (KeyValuePair<string, Item> kv in pre)
            {
                Item a = kv.Value, b;
                if (kv.Key.StartsWith("field/SimUpdate.") || kv.Key.StartsWith("field/LookAtManager.")) continue;  // the update task runs while held
                if (!post.TryGetValue(kv.Key, out b)) { diffs.Add(kv.Key + " gone"); continue; }
                bool ok;
                if (a.Kind == 'V') ok = a.S == b.S;
                else if (a.Kind == 'F') ok = FreezeCore.FloatClose(a.F, b.F);
                else if (a.Kind == 'A')
                {
                    long want = a.L;
                    foreach (Seg sg in segs) want = FreezeCore.NewDeadline(a.Rule, want, a.Period, sg.Now, sg.H);
                    ok = want == b.L;
                    if (!ok) diffs.Add(kv.Key + " deadline want " + want + " got " + b.L + " (rule R" + a.Rule + ")");
                    continue;
                }
                else if (a.Kind == 'D' || a.Kind == 'T')
                {
                    long want = a.L;
                    foreach (Seg sg in segs) want = FreezeCore.ShiftTicks(want, sg.H, a.Days);
                    ok = want == b.L;
                    if (!ok) diffs.Add(kv.Key + " want " + want + " got " + b.L);
                    continue;
                }
                else
                {
                    float want = a.F;
                    foreach (Seg sg in segs) want = FreezeCore.ShiftFloat(want, a.Kind, sg.H, a.Days);
                    ok = FreezeCore.FloatClose(want, b.F);
                    if (!ok) diffs.Add(kv.Key + " want " + want.ToString("R") + " got " + b.F.ToString("R"));
                    continue;
                }
                if (!ok) diffs.Add(kv.Key + " was " + Show(a) + " now " + Show(b));
            }
            foreach (string k in post.Keys) if (!pre.ContainsKey(k)) diffs.Add(k + " new");
            return diffs;
        }

        static string Show(Item i) { return i.Kind == 'V' ? i.S : i.Kind == 'F' ? i.F.ToString("R") : i.L.ToString(); }

        // ---- hold and release ----

        static string Refuse(SimDescription d, string why)
        {
            cRefused++;
            string line = "atlas:freeze RESULT REFUSED hold sim " + (d != null ? d.SimDescriptionId.ToString() : "?") + ": " + why;
            if (sLines.Allow("refused " + why)) Say(line);
            return line;
        }

        public static string Hold(SimDescription d, bool check) { return Hold(d, check, null, null); }

        static string Hold(SimDescription d, bool check, Dictionary<string, Item> pre, List<Seg> segs)
        {
            if (!sOn) return Refuse(d, "off");
            if (NraasSp()) return Refuse(d, "nraas-storyprogression");
            if (d == null) return Refuse(d, "no-sim");
            if (sInSave && pre == null) return Refuse(d, "in-save");
            if (sHeld.ContainsKey(d.SimDescriptionId)) return Refuse(d, "already-held");
            if (sRelPending.ContainsKey(d.SimDescriptionId)) return Refuse(d, "release-pending");
            if (d.CreatedSim == null) return Refuse(d, "no-sim-object");
            if (d.CreatedSim == Sim.ActiveActor) return Refuse(d, "selected");
            if (Scope.HouseholdExempt(d.CreatedSim)) return Refuse(d, "household");   // G-633: household and unknown scope never held
            if (d.IsPregnant) return Refuse(d, "pregnant");
            Held h = new Held(); h.Desc = d; h.Id = d.SimDescriptionId;
            try
            {
                AlarmReflect();
                sHeld[h.Id] = h; sHeldCount = sHeld.Count; sLinkCache.Clear();
                List<object> timers = TimersOf(h.Id);
                if (pre != null) { h.Pre = pre; h.Segs = segs; } else if (check) h.Pre = Snap(h, timers);
                int r1 = 0, r2 = 0, r3 = 0, oneShot = 0;
                foreach (object t in timers)
                {
                    HeldTimer ht = Describe(t);
                    QueueRemove(t);
                    h.Timers.Add(ht);
                    if (ht.Rule == FreezeCore.kR1) r1++; else if (ht.Rule == FreezeCore.kR3) r3++; else r2++;
                    // FZ-2 watch item (§11.3 H5): a one-shot not on the hour-of-day list gets R2; a new hour-of-day site would show here
                    if (ht.Rule == FreezeCore.kR2 && ht.Period == 0) { oneShot++; cOneShotR2++; Verbose("oneshot-r2", "sim " + h.Id + " " + ht.Name); }
                    Verbose("alarm", "sim " + h.Id + " hold " + ht.Name + " rule R" + ht.Rule + " deadline " + ht.Deadline);
                }
                AgingOff(h);
                int statics = DropStatics(d);
                h.Start = SimClock.CurrentTicks;
                h.Stamps = Stamps(h);
                h.Pump0 = cPump; h.Actors0 = cActors; h.Desc0 = cDesc; h.Listener0 = cListener; h.Decay0 = cDecay;
                cHolds++;
                string line = "atlas:freeze RESULT PASS hold sim " + h.Id + " (" + d.FullName + "): alarms " + timers.Count + " (R1 " + r1 + " R2 " + r2 + " R3 " + r3 + ", one-shot R2 " + oneShot
                    + "), aging " + (h.Aging != null ? "off-list" : "not-listed") + ", static lists " + statics + ", tick " + h.Start + (h.Pre != null ? ", check armed (" + h.Pre.Count + " items)" : "");
                if (pre == null || sLines.Allow("rehold")) Say(line);
                return line;
            }
            catch (Exception e)
            {
                Error("hold", h.Id, e);
                try { ReleaseCore(h, "hold-failed"); } catch (Exception e2) { Error("hold-undo", h.Id, e2); }
                return "atlas:freeze RESULT FAIL hold sim " + h.Id + ": " + e.GetType().Name + ": " + e.Message;
            }
        }

        public static string Release(ulong id, string why)
        {
            Held h;
            if (!sHeld.TryGetValue(id, out h)) return "atlas:freeze RESULT REFUSED release sim " + id + ": not held";
            return ReleaseCore(h, why);
        }

        // Release: every timer and every step has its own try. A Sim whose timers or aging state did not all go back stays
        // in sRelPending (a new hold of it is refused) and the hourly check retries the rest; the release line says FAIL
        // with the count, so a failure is never silent. Field errors are counted but not retried (a retry would move the
        // fields that did move twice).
        static readonly Dictionary<ulong, Held> sRelPending = new Dictionary<ulong, Held>();

        static string ReleaseCore(Held h, string why)
        {
            Park.BeforeRelease(h.Id, why);  // a parked Sim is unparked before any hold step goes back
            sHeld.Remove(h.Id); sHeldCount = sHeld.Count; sLinkCache.Clear();
            h.RelNow = SimClock.CurrentTicks; h.RelH = h.Start > 0 ? h.RelNow - h.Start : 0; h.Why = why;
            h.AgingDone = false; h.FieldsDone = false;
            cReleases++;
            Seg sg = new Seg(); sg.H = h.RelH; sg.Now = h.RelNow; h.Segs.Add(sg);
            return ReleaseSteps(h);
        }

        static string ReleaseSteps(Held h)
        {
            long now = h.RelNow, H = h.RelH;
            int back = 0, dropped = 0, r1 = 0, r2 = 0, r3 = 0, fields = 0, days = 0, written = 0, fails = 0;
            object q = null;
            try { q = fQueue.GetValue(AlarmManager.Global); }
            catch (Exception e) { fails++; Error("release alarm-queue", h.Id, e); }
            if (q != null)
                foreach (HeldTimer t in new List<HeldTimer>(h.Timers))
                {
                    try
                    {
                        if (!StillRegistered(t.T)) { dropped++; cAlarmDropped++; Verbose("alarm-drop", "sim " + h.Id + " " + t.Name + " cancelled while held"); }
                        else
                        {
                            // docs/042 §5.1 decision: an aging-state alarm that fell due inside the held window is not shifted, EA's
                            // callback fires at the release (as on a vanilla trip, where the away Sim's birthday comes at the return)
                            long nd = FreezeCore.ReleaseDeadline(t.Rule, t.Deadline, t.Period, now, H, t.Name != null && t.Name.StartsWith("AgingState."));
                            if (nd == now && t.Deadline != now && t.Name != null && t.Name.StartsWith("AgingState.")) { cAgingDue++; Say("atlas:freeze aging-due sim " + h.Id + ": " + t.Name + " fell due while held, fires at the release"); }
                            SetDeadline(t.T, nd);
                            mQueueAdd.Invoke(q, new object[] { nd, t.T });
                            back++;
                            if (t.Rule == FreezeCore.kR1) r1++; else if (t.Rule == FreezeCore.kR3) r3++; else r2++;
                        }
                        h.Timers.Remove(t);
                    }
                    catch (Exception e) { fails++; Error("release alarm " + t.Name, h.Id, e); }
                }
            if (!h.AgingDone)
            {
                try { AgingBack(h); h.AgingDone = true; }
                catch (Exception e) { fails++; Error("release aging", h.Id, e); }
            }
            if (!h.FieldsDone)
            {
                int e0 = cErrors;
                try { if (H > 0) fields = ShiftFields(h, H, ref days, ref written); }
                catch (Exception e) { Error("release fields", h.Id, e); }
                h.FieldsDone = true;
                fails += cErrors - e0;
            }
            bool pending = h.Timers.Count > 0 || !h.AgingDone;
            if (pending) sRelPending[h.Id] = h; else sRelPending.Remove(h.Id);
            if (fails > 0) cReleaseFail++;
            string line = "atlas:freeze RESULT " + (fails == 0 ? "PASS" : "FAIL") + " release sim " + h.Id + " (" + h.Why + "): H " + H + " ticks (" + (H / (double)FreezeCore.kTicksPerHour).ToString("0.00")
                + " h), alarms back " + back + " (R1 " + r1 + " R2 " + r2 + " R3 " + r3 + ", dropped " + dropped + "), stamps moved " + fields + " (whole days " + days + ", written while held " + written + ")"
                + ", guard hits pump " + (cPump - h.Pump0) + " actors " + (cActors - h.Actors0) + " descriptions " + (cDesc - h.Desc0) + " listeners " + (cListener - h.Listener0) + " decay " + (cDecay - h.Decay0)
                + (fails > 0 ? ", failed steps " + fails + (pending ? " (pending: " + h.Timers.Count + " timers" + (h.AgingDone ? "" : ", aging") + ", retried hourly)" : "") : "");
            if (h.Why != "save" || fails > 0 || sLines.Allow("save-release")) Say(line);
            return line;
        }

        static void RetryPending()
        {
            foreach (Held h in new List<Held>(sRelPending.Values))
            {
                string r = ReleaseSteps(h);
                Say("atlas:freeze release-retry sim " + h.Id + ": " + (sRelPending.ContainsKey(h.Id) ? "still pending" : "done") + " (" + r + ")");
            }
        }

        // the check at a final release: pre snapshot through the segments against now
        static string Check(Held h)
        {
            if (h.Pre == null) return "";
            try
            {
                AlarmReflect();
                sHeld[h.Id] = h; sHeldCount = sHeld.Count; sLinkCache.Clear();  // TimersOf links through the held set
                List<object> timers;
                try { timers = TimersOf(h.Id); } finally { sHeld.Remove(h.Id); sHeldCount = sHeld.Count; sLinkCache.Clear(); }
                Dictionary<string, Item> post = Snap(h, timers);
                List<string> diffs = Compare(h.Pre, post, h.Segs);
                string head = "atlas:freeze check " + (diffs.Count == 0 ? "PASS" : "FAIL") + " sim " + h.Id + ": items " + h.Pre.Count + ", segments " + h.Segs.Count + ", diffs " + diffs.Count;
                if (diffs.Count == 0) cChecksPass++; else cChecksFail++;
                Say(head);
                for (int i = 0; i < diffs.Count && i < 12; i++) Say("atlas:freeze check diff sim " + h.Id + ": " + diffs[i]);
                return head;
            }
            catch (Exception e) { Error("check", h.Id, e); cChecksFail++; return "atlas:freeze check FAIL sim " + h.Id + ": threw " + e.GetType().Name; }
        }

        // ---- save bracket (§11.2 "release before every native save, hold again after") ----

        // never throws: a failure is logged and the save goes on (with what was released so far)
        internal static object SaveBeginBoxed(string kind)
        {
            try { return SaveBegin(kind); }
            catch (Exception e) { Error("save-begin " + kind, 0, e); return null; }
        }
        internal static void SaveEndBoxed(object l, string kind, uint result)
        {
            try { SaveEnd(l as List<Held>, kind, result); }
            catch (Exception e) { sInSave = false; Error("save-end " + kind, 0, e); }
        }

        static List<Held> SaveBegin(string kind)
        {
            if (sHeldCount == 0) return null;
            sInSave = true;
            List<Held> l = new List<Held>(sHeld.Values);
            foreach (Held h in l)
            {
                try { ReleaseCore(h, "save"); cSaveRelease++; }
                catch (Exception e) { Error("save-release", h.Id, e); }
            }
            Say("atlas:freeze " + kind + " released " + l.Count + " before the native save");
            return l;
        }

        static void SaveEnd(List<Held> l, string kind, uint result)
        {
            sInSave = false;
            if (l == null) return;
            int ok = 0;
            foreach (Held h in l)
            {
                string r = Hold(h.Desc, false, h.Pre, h.Segs);
                if (r.StartsWith("atlas:freeze RESULT PASS")) { ok++; cSaveRehold++; sHeld[h.Desc.SimDescriptionId].AutoReleaseAt = h.AutoReleaseAt; Park.AfterRehold(h.Id, false); }
            }
            Say("atlas:freeze " + kind + " held again " + ok + "/" + l.Count + " after the native save (result " + result + ")");
        }

        // ---- world events ----

        static void OnLoadFinished()
        {
            sLines.Reset();
            AlarmManager.Global.AddAlarmRepeating(1f, TimeUnit.Hours, HourlyCheck, 1f, TimeUnit.Hours, "Atlas freeze hourly check", AlarmType.NeverPersisted, null);
            EventTracker.AddListener(EventTypeId.kEventSimSelected, OnSimSelected);  // static handler: no target, never held
            string key = SaveKey();
            if (sReholdAfterLoad.Count > 0 && key != sReholdKey)
            {
                cLoadCleared++;
                Say("atlas:freeze load-rehold cleared " + sReholdAfterLoad.Count + ": another save or world loaded");
                sReholdAfterLoad.Clear();
                Park.ForgetWishes();
            }
            sReholdKey = key;
            // RG-3 placement file (Park.cs, [Regions] Placement=1): a cold load names the Sims held at the save
            try { foreach (ulong id in Placement.OnLoad()) if (!sReholdAfterLoad.Contains(id)) sReholdAfterLoad.Add(id); }
            catch (Exception e) { Error("place-load", 0, e); }
            if (sReholdAfterLoad.Count == 0) return;
            // after EA's and NRaas Overwatch's load-up (both put the Sim back on the aging list), 1 sim-minute later
            AlarmManager.Global.AddAlarm(1f, TimeUnit.Minutes, ReholdAfterLoad, "Atlas freeze re-hold after load", AlarmType.NeverPersisted, null);
        }

        static void ReholdAfterLoad()
        {
            List<ulong> ids = new List<ulong>(sReholdAfterLoad);
            sReholdAfterLoad.Clear();
            foreach (ulong id in ids)
            {
                SimDescription d = FindDesc(id);
                string r = Hold(d, true);  // the check is armed at the re-hold too: the release compares with the state at the load
                if (r.StartsWith("atlas:freeze RESULT PASS")) { cLoadRehold++; Park.AfterRehold(id, true); }
                Say("atlas:freeze load-rehold sim " + id + ": " + (r.StartsWith("atlas:freeze RESULT PASS") ? "held" : r));
            }
        }

        static string SaveKey()
        {
            string save = "", world = "";
            try { save = Sims3.Gameplay.GameStates.LoadFileName ?? ""; } catch (Exception) { }
            try { world = World.GetWorldFileName() ?? ""; } catch (Exception) { }
            return save + "|" + world;
        }

        // the selected Sim is never held (checked live): selecting a held Sim releases it
        static ListenerAction OnSimSelected(Event e)
        {
            try { ReleaseSelected(); } catch (Exception ex) { Error("selected", 0, ex); }
            return ListenerAction.Keep;
        }

        static void ReleaseSelected()
        {
            Sim a = Sim.ActiveActor;
            if (a == null || a.SimDescription == null || !IsHeld(a.SimDescription)) return;
            ulong id = a.SimDescription.SimDescriptionId;
            cSelectedRelease++;
            Say("atlas:freeze selected sim " + id + ": held Sim selected, released");
            sResult = FinalRelease(id, "selected"); sCommand = "release";
        }

        static void OnQuit()
        {
            // a quit without a save: nothing of the hold is in any file; the ids are kept for an in-session reload
            if (sHeldCount > 0) sReholdKey = SaveKey();
            foreach (ulong id in sHeld.Keys) if (!sReholdAfterLoad.Contains(id)) sReholdAfterLoad.Add(id);
            if (sHeldCount > 0) Say("atlas:freeze quit with " + sHeldCount + " held: dropped, held again after the next load of the same save and world");
            sHeld.Clear(); sHeldCount = 0; sLinkCache.Clear(); sRelPending.Clear();
        }

        // Callers outside this file (the region switch, RG-3) name the Sims to hold after a load.
        // The list is kept for the next load of the same save and world only (sReholdKey).
        public static void HoldAfterLoad(ulong id) { if (!sReholdAfterLoad.Contains(id)) sReholdAfterLoad.Add(id); }

        // ---- commands (debug and test: hold / release / watch for N sim-hours) ----

        // "hold <who> [hours]" holds and arms the check; with hours, releases by itself after that many sim-hours and logs the
        // check. "watch <who> <hours>" (control arm): snapshot without a hold, compare after N hours as if it had been held.
        // "release <who|all>", "status". who = auto | sim id | first name.
        public static string Command(string text)
        {
            string[] w = (text ?? "").Trim().Split(' ');
            sCommand = w[0];
            string r;
            try { r = Run(w); }
            catch (Exception e) { Error("command " + w[0], 0, e); r = "atlas:freeze RESULT FAIL " + w[0] + ": " + e.GetType().Name + ": " + e.Message; }
            sResult = r;
            return r;
        }

        static string Run(string[] w)
        {
            if (w[0] == "status") return Status();
            if (w[0] == "release")
            {
                if (w.Length > 1 && w[1] == "all") { string last = "atlas:freeze RESULT PASS release none held"; foreach (ulong id in new List<ulong>(sHeld.Keys)) last = FinalRelease(id, "command"); return last; }
                SimDescription d = Pick(w.Length > 1 ? w[1] : "auto", true);
                return d == null ? "atlas:freeze RESULT REFUSED release: no held Sim matches" : FinalRelease(d.SimDescriptionId, "command");
            }
            if (w[0] == "hold" || w[0] == "watch")
            {
                SimDescription d = Pick(w.Length > 1 ? w[1] : "auto", false);
                if (d == null) return Refuse(null, "no-candidate (a household member with a Sim object that is not selected and not pregnant)");
                float hours = 0;
                if (w.Length > 2 && !float.TryParse(w[2], out hours)) return "atlas:freeze RESULT FAIL bad hours " + w[2];
                if (w[0] == "watch") return Watch(d, hours);
                return HoldTimed(d, hours, true);
            }
            return "atlas:freeze RESULT FAIL unknown command " + w[0] + " (hold, watch, release, status)";
        }

        // hold (check armed when check), auto release after hours > 0; also the park's hold (Park.TryPark)
        internal static string HoldTimed(SimDescription d, float hours, bool check)
        {
            string r = Hold(d, check);
            if (hours > 0 && r.StartsWith("atlas:freeze RESULT PASS"))
            {
                Held h = sHeld[d.SimDescriptionId];
                h.AutoReleaseAt = h.Start + SimClock.ConvertToTicks(hours, TimeUnit.Hours);
                ulong id = d.SimDescriptionId;  // the closure keeps the id only, so the hold's own scan never links this alarm to the Sim
                AlarmManager.Global.AddAlarm(hours, TimeUnit.Hours, delegate { AutoRelease(id); }, "Atlas freeze auto release", AlarmType.NeverPersisted, null);
            }
            return r;
        }

        // for Park.cs: final release with the check, the description by id, the held ids, the aging list
        internal static string ReleaseFor(ulong id, string why) { string r = FinalRelease(id, why); sResult = r; sCommand = "release"; return r; }
        internal static SimDescription FindDescPub(ulong id) { return FindDesc(id); }
        internal static SimDescription PickPub(string who) { return Pick(who, false); }
        internal static List<ulong> HeldIds() { return new List<ulong>(sHeld.Keys); }
        internal static long HeldSince(ulong id) { Held h; return sHeld.TryGetValue(id, out h) ? h.Start : 0; }
        internal static IList AgingListPub() { return AgingList(); }
        internal static void ValPub(Dictionary<string, Item> s, string k, string v) { Val(s, k, v); }

        static void AutoRelease(ulong id)
        {
            Held h;
            if (sHeld.TryGetValue(id, out h)) { sResult = FinalRelease(id, "auto"); sCommand = "release"; }
            else if (sWatch != null && sWatch.Id == id) { sResult = WatchEnd(); sCommand = "watch-end"; }
        }

        static string FinalRelease(ulong id, string why)
        {
            Held h;
            if (!sHeld.TryGetValue(id, out h)) return "atlas:freeze RESULT REFUSED release sim " + id + ": not held";
            string r = ReleaseCore(h, why);
            string c = Check(h);
            return c.Length == 0 ? r : c.StartsWith("atlas:freeze check PASS") ? r + "; " + c : "atlas:freeze RESULT FAIL " + c;
        }

        static Held sWatch;
        static string Watch(SimDescription d, float hours)
        {
            AlarmReflect();
            Held h = new Held(); h.Desc = d; h.Id = d.SimDescriptionId; h.Start = SimClock.CurrentTicks;
            sHeld[h.Id] = h; sHeldCount = sHeld.Count; sLinkCache.Clear();
            try { h.Pre = Snap(h, TimersOf(h.Id)); } finally { sHeld.Remove(h.Id); sHeldCount = sHeld.Count; sLinkCache.Clear(); }
            sWatch = h;
            ulong id = h.Id;
            if (hours > 0) AlarmManager.Global.AddAlarm(hours, TimeUnit.Hours, delegate { AutoRelease(id); }, "Atlas freeze watch end", AlarmType.NeverPersisted, null);
            string line = "atlas:freeze RESULT PASS watch sim " + h.Id + " (" + d.FullName + "): control arm, no hold, " + h.Pre.Count + " items";
            Say(line);
            return line;
        }

        static string WatchEnd()
        {
            Held h = sWatch; sWatch = null;
            Seg sg = new Seg(); sg.Now = SimClock.CurrentTicks; sg.H = sg.Now - h.Start; h.Segs.Add(sg);
            string c = Check(h);  // expected to differ: an unheld Sim lives through H
            int diffs = 0;
            int at = c.LastIndexOf("diffs ");
            if (at >= 0) int.TryParse(c.Substring(at + 6), out diffs);
            string line = "atlas:freeze RESULT " + (diffs > 0 ? "PASS" : "FAIL") + " control sim " + h.Id + ": diffs " + diffs + " (an unheld Sim must differ, else the check cannot see a change)";
            Say(line);
            return line;
        }

        static SimDescription Pick(string who, bool heldOnly)
        {
            Household hh = Household.ActiveHousehold;
            if (heldOnly)
            {
                foreach (Held h in sHeld.Values) if (who == "auto" || who == h.Id.ToString() || who == h.Desc.FirstName) return h.Desc;
                return null;
            }
            if (who != "auto")
            {
                ulong id;
                if (ulong.TryParse(who, out id)) return FindDesc(id);
                if (hh != null) foreach (SimDescription d in hh.AllSimDescriptions) if (d.FirstName == who) return d;
                return null;
            }
            if (hh == null) return null;
            SimDescription best = null;
            foreach (SimDescription d in hh.AllSimDescriptions)
            {
                if (d.CreatedSim == null || d.CreatedSim == Sim.ActiveActor || d.IsPregnant || sHeld.ContainsKey(d.SimDescriptionId)) continue;
                if (best == null || (d.TeenOrAbove && !best.TeenOrAbove)) best = d;
            }
            return best;
        }

        static SimDescription FindDesc(ulong id)
        {
            if (Household.sHouseholdList == null) return null;
            foreach (Household hh in Household.sHouseholdList) foreach (SimDescription d in hh.AllSimDescriptions) if (d.SimDescriptionId == id) return d;
            return null;
        }

        public static Dictionary<string, object> State()
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            double hours = 0;
            foreach (Held h in sHeld.Values) hours = Math.Max(hours, (SimClock.CurrentTicks - h.Start) / (double)FreezeCore.kTicksPerHour);
            r["on"] = sOn; r["held"] = sHeldCount; r["heldHours"] = hours; r["watching"] = sWatch != null;
            r["watchHours"] = sWatch != null ? (SimClock.CurrentTicks - sWatch.Start) / (double)FreezeCore.kTicksPerHour : 0.0;
            r["pending"] = sRelPending.Count;
            r["command"] = sCommand ?? ""; r["result"] = sResult ?? "";
            r["pass"] = sResult != null && sResult.StartsWith("atlas:freeze RESULT PASS");
            r["failed"] = sResult != null && !sResult.StartsWith("atlas:freeze RESULT PASS");
            r["checksPass"] = cChecksPass; r["checksFail"] = cChecksFail; r["errors"] = cErrors;
            return r;
        }

        public static string Status()
        {
            string s = "atlas:freeze status: on " + sOn + ", hooks " + sHooksOk + "/" + sHooksAll + ", save bracket " + sBracket + ", held " + sHeldCount + ", release pending " + sRelPending.Count
                + ", holds " + cHolds + ", releases " + cReleases + " (failed " + cReleaseFail + ", selected " + cSelectedRelease + ")"
                + ", refused " + cRefused + ", errors " + cErrors + ", guard hits pump " + cPump + " actors " + cActors + " descriptions " + cDesc + " listeners " + cListener + " decay " + cDecay
                + ", save release " + cSaveRelease + " re-hold " + cSaveRehold + ", load re-hold " + cLoadRehold + ", aging re-added " + cAgingReadd + ", aging due at release " + cAgingDue + ", alarms dropped " + cAlarmDropped + ", one-shot R2 " + cOneShotR2
                + ", checks pass " + cChecksPass + " fail " + cChecksFail + ", unhide skipped " + cUnhideSkip + ", hook errors " + cHookErrors
                + ", load re-hold cleared " + cLoadCleared + ", load re-hold list " + sReholdAfterLoad.Count + ", gone dropped " + cGoneDropped + ", died released " + cDiedReleased + ", link cache " + sLinkCache.Count + "/" + kLinkCacheMax + ", suppressed lines: " + sLines.Summary();
            Say(s);
            return s;
        }

        static bool NraasSp()
        {
            foreach (Assembly a in AppDomain.CurrentDomain.GetAssemblies()) if (a.GetName().Name.StartsWith("NRaasStoryProgression")) return true;
            return false;
        }

        // ---- in-game self-check (the offline one is tools/selftest/freeze) ----

        static int SelfCheck()
        {
            int n = 0;
            try
            {
                Rows();
                if (Rows().Count + FreezeCore.kSkipped.Length != 99) throw new InvalidOperationException("field list size " + Rows().Count);
                n++;
                if (FreezeCore.NewDeadline(FreezeCore.kR3, 1000, 0, 200000, 60000) != 1000 + 2 * FreezeCore.kTicksPerDay) throw new InvalidOperationException("R3");
                n++;
                if (FreezeCore.NewDeadline(FreezeCore.kR1, 100000, FreezeCore.kTicksPerDay, 200000, 120000) != 100000 + 2 * FreezeCore.kTicksPerDay) throw new InvalidOperationException("R1");
                n++;
                if (SimClock.ConvertToTicks(1f, TimeUnit.Days) != FreezeCore.kTicksPerDay || SimClock.ConvertToTicks(1f, TimeUnit.Hours) != FreezeCore.kTicksPerHour)
                    throw new InvalidOperationException("tick units of this game build differ");
                n++;
                sIntegrity = new Dictionary<EventTypeId, bool>();
                foreach (string e in FreezeCore.kIntegrityEvents)
                {
                    try { sIntegrity[(EventTypeId)Enum.Parse(typeof(EventTypeId), e)] = true; }
                    catch (Exception) { Say("atlas:freeze self-check: integrity event " + e + " not in this build"); }
                }
                n++;
                AlarmReflect();
                n++;
                return n;
            }
            catch (Exception e) { Say("atlas:freeze self-check FAIL after " + n + " checks: " + e.Message); return 0; }
        }
    }

    // ---- hook classes (bodies swapped onto the game methods; each *Orig receives the original) ----

    public class FzAutonomyHook
    {
        public void UpdateHook()
        {
            if (Freeze.sHeldCount != 0)
            {
                bool held = false;
                try
                {
                    Sim a = ((Autonomy)(object)this).Actor;
                    held = a != Sim.ActiveActor && Freeze.IsHeldSim(a);  // the selected Sim always runs (checked live)
                }
                catch (Exception) { Freeze.cHookErrors++; }
                if (held) { Freeze.cPump++; return; }
            }
            UpdateOrig();
        }
        public void UpdateOrig() { }
    }

    public class FzMembersHook
    {
        public List<Sim> ActorsHook(CASAGSAvailabilityFlags type)
        {
            List<Sim> r = ActorsOrig(type);
            if (Freeze.sHeldCount != 0 && r != null)
            {
                try { if (r.RemoveAll(Freeze.IsHeldSim) > 0) Freeze.cActors++; }
                catch (Exception) { Freeze.cHookErrors++; }
            }
            return r;
        }
        public List<Sim> ActorsOrig(CASAGSAvailabilityFlags type) { return null; }
    }

    public class FzListenerHook
    {
        public bool ApplyHook(Event e)
        {
            if (Freeze.sHeldCount != 0)
            {
                bool held = false;
                try { held = Freeze.ListenerHeld((EventListener)(object)this, e); }
                catch (Exception) { Freeze.cHookErrors++; }
                if (held) return false;
            }
            return ApplyOrig(e);
        }
        public bool ApplyOrig(Event e) { return false; }
    }

    public class FzInstanceHooks
    {
        // one pair per hooked instance method (a stub can carry one original only)
        public void VoidHook0() { FreezeCore.HideToken t = Freeze.Hide(); try { VoidOrig0(); } finally { Freeze.Unhide(t); } }
        public void VoidOrig0() { }
        public void VoidHook1() { FreezeCore.HideToken t = Freeze.Hide(); try { VoidOrig1(); } finally { Freeze.Unhide(t); } }
        public void VoidOrig1() { }
        public void VoidHook2() { FreezeCore.HideToken t = Freeze.Hide(); try { VoidOrig2(); } finally { Freeze.Unhide(t); } }
        public void VoidOrig2() { }
        public void VoidHook3() { FreezeCore.HideToken t = Freeze.Hide(); try { VoidOrig3(); } finally { Freeze.Unhide(t); } }
        public void VoidOrig3() { }
        public void VoidHook4() { FreezeCore.HideToken t = Freeze.Hide(); try { VoidOrig4(); } finally { Freeze.Unhide(t); } }
        public void VoidOrig4() { }
        public void VoidHook5() { FreezeCore.HideToken t = Freeze.Hide(); try { VoidOrig5(); } finally { Freeze.Unhide(t); } }
        public void VoidOrig5() { }
        public void VoidHook6() { FreezeCore.HideToken t = Freeze.Hide(); try { VoidOrig6(); } finally { Freeze.Unhide(t); } }
        public void VoidOrig6() { }
        public void VoidHook7() { FreezeCore.HideToken t = Freeze.Hide(); try { VoidOrig7(); } finally { Freeze.Unhide(t); } }
        public void VoidOrig7() { }
        public bool BoolHook0() { FreezeCore.HideToken t = Freeze.Hide(); try { return BoolOrig0(); } finally { Freeze.Unhide(t); } }
        public bool BoolOrig0() { return false; }
    }

    public static class FzStaticHooks
    {
        public static void DecayHook()
        {
            if (Freeze.sHeldCount == 0) { DecayOrig(); return; }
            // the held Sims' pairs leave the decay tables for this pass (the way the loop skips a boarding-school pupil)
            // Slot order: a held Sim's own row is swapped in place (same key), but its pair leaves each partner's row and goes
            // back at the end of that row, so the partner's enumeration order changes after a pass (the values do not).
            Dictionary<SimDescription, Dictionary<SimDescription, Relationship>> all = Relationship.sAllRelationships;
            FreezeCore.PullToken<SimDescription, Relationship> t = null;
            try
            {
                t = FreezeCore.PullOut(all, Freeze.IsHeld);
                if (t.RowKey.Count > 0) Freeze.cDecay++;
                DecayOrig();
            }
            finally { if (t != null) FreezeCore.PutBack(all, t); }
        }
        public static void DecayOrig() { }

        // household export (X1): released before, held again after, like a save
        public static bool ExportHook(string name, Sims3.SimIFace.CustomContent.IMetaTagExporter tags)
        {
            object l = Freeze.SaveBeginBoxed("export");
            bool r = false;
            try { r = ExportOrig(name, tags); }
            finally { Freeze.SaveEndBoxed(l, "export", r ? 0u : 1u); }
            return r;
        }
        public static bool ExportOrig(string name, Sims3.SimIFace.CustomContent.IMetaTagExporter tags) { return false; }
        public static void AlienHook() { FreezeCore.HideToken t = Freeze.Hide(); try { AlienOrig(); } finally { Freeze.Unhide(t); } }
        public static void AlienOrig() { }
        public static void PassportDiedHook(SimDescription d) { FreezeCore.HideToken t = Freeze.Hide(); try { PassportDiedOrig(d); } finally { Freeze.Unhide(t); } }
        public static void PassportDiedOrig(SimDescription d) { }
        public static void RewardsHook() { FreezeCore.HideToken t = Freeze.Hide(); try { RewardsOrig(); } finally { Freeze.Unhide(t); } }
        public static void RewardsOrig() { }
        public static List<SimDescription> HostsHook(Sims3.Gameplay.Situations.Party.PartyType p) { FreezeCore.HideToken t = Freeze.Hide(); try { return HostsOrig(p); } finally { Freeze.Unhide(t); } }
        public static List<SimDescription> HostsOrig(Sims3.Gameplay.Situations.Party.PartyType p) { return null; }
        public static SimDescription GuestHook(SimDescription host, Sims3.Gameplay.Situations.Party.PartyType p) { FreezeCore.HideToken t = Freeze.Hide(); try { return GuestOrig(host, p); } finally { Freeze.Unhide(t); } }
        public static SimDescription GuestOrig(SimDescription host, Sims3.Gameplay.Situations.Party.PartyType p) { return null; }
        public static bool TeensHook() { FreezeCore.HideToken t = Freeze.Hide(); try { return TeensOrig(); } finally { Freeze.Unhide(t); } }
        public static bool TeensOrig() { return false; }
        public static void ReputationHook() { FreezeCore.HideToken t = Freeze.Hide(); try { ReputationOrig(); } finally { Freeze.Unhide(t); } }
        public static void ReputationOrig() { }
    }
}
