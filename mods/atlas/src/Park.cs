// Frozen park (docs/022 §6.3 step 4, §11.4 gaps, docs/030 G-202) and the RG-3 placement file (docs/022 §6.3 step 3,
// G-203). A Sim held by the FZ-1 hold (Freeze.cs), never a household one (F6 below), is also parked: hidden from view, autonomy and its own tasks
// stopped, no routing, no aging re-roll, and restored exactly at release. Behind atlas.ini [Regions] FrozenPark=1 (default
// 0: nothing is swapped, every park command is refused); needs FreezeLeftBehind=1. Placement=1 (default 0) adds the
// placement file. Doc: docs/042.
//
// EA's own mechanisms first (decompiled Steam 1.67, local only):
//   hide          HiddenFlags.Model on the Sim (GameObject.SetHiddenFlags; FadeIn clears exactly this bit). Not the rabbit
//                 hole's opacity: SimUpdate writes the opacity back for high-LOD Sims, and opacity has no read-back
//   footprint     SimRoutingComponent.DisableDynamicFootprint, as RabbitHole.AnimateEnterRabbitHole does
//   pie menu      Sim.DisablePieMenuOnSim (GetAllInteractionsForActor returns nothing: no player and no autonomous
//                 interaction on the Sim), as GameStates.PerformEarlyDepartureToHomeWorld (EA's travel "away" state)
//   autonomy      Autonomy.IncrementAutonomyDisabled / DecrementAutonomyDisabled, the away state's counter; FZ-1's pump
//                 guard stays under it
//   motives       Motive.SetDecay(false) per motive and its own value back at release (the away state's
//                 FreezeDecayEverythingExcept also sets every motive to ideal: not exact, so not used)
//   own tasks     the high-LOD body of SimUpdate.Simulate (curfew buffs, hair, fairy aura, look-ats, body shape, trait and
//                 environment buffs) is EA's own low-LOD skip: Autonomy.IsSufficientlyOnScreenForHighLODSimulation answers
//                 false for a parked Sim (the low-LOD branch does nothing for a selectable Sim)
// Bypass writers, each hooked (no-gaps rule) or re-asserted:
//   queue         InteractionQueue.InsertInteraction (every add, push and continuation ends there): refused for a parked
//                 actor the way EA refuses a failed Test (CallCallbackOnFailure, false). So nothing routes
//   hidden flags  GameObject.SetHiddenFlags (also FadeIn's): a write on a parked Sim becomes the value restored at unpark,
//                 the object keeps Model. The minute tick re-asserts (counter rehide) in case the swap was refused
//   aging         AgingManager.AddSimDescription returns the state without listing it for a parked Sim (no daily pass, so
//                 no elder death roll and no birthday alarm draw); the minute tick takes off any direct list write
//   footprint, pie menu, motive decay, autonomy counter: no hook; the minute tick and the save gate compare each with
//                 what the park set; a foreign write is adopted as the value restored at unpark and the park value is
//                 asserted again (counters refoot, repie, redecay, reaut; the hidden flags work the same way, rehide)
//   position      not hooked: nothing of the Sim moves it; a move by other code is reported at unpark (drift) and the
//                 check shows it
// Safe point: a park is applied only with an empty queue, no running interaction, no route and the standing posture
// (ParkCore.Safe), checked every sim-minute up to [Regions] ParkWaitMin (default 60), then refused (wait-timeout).
// Household rule (F6, docs/030 G-633, 2026-11-27 review): household Sims stay untouched, so the park never acts on them:
// every Sim Scope.HouseholdExempt names (active household, selectable, selected, unknown scope) is refused with
// "household" / "selected" / "unknown-scope", checked at request, at apply, in every hook and by the minute tick, which
// releases a parked Sim that became household scope. [Experimental] HouseholdToo does not lift it (a freeze is no
// realistic-only site). The machinery stays for Sims the player does not control; it is still exact: every value it
// changes is read before and written back at release, and the FZ-1 check compares position, hidden flags, footprint,
// pie menu flag, autonomy counter and motive decay flags. The C-042-3/8 exactness claims are unproven (no game run).
// Saves: SaveBracket gate "park", order 5 (free; before the rings guard 10): every parked Sim's live values must equal
// what the park set (after the adopt step), else the save is refused (kRefuseCode) and the line says which; a travel
// save cannot be refused and is logged. Handler "park", order 15 (free; runs before freeze 20 and after it on the way
// back): every park is undone before EA's save (each value read back after the write; a miss fails the unpark line) and
// applied again after without the safe-point wait (the Sim did not run in between), so a .sims3 never holds a parked Sim. Placement=1 writes the
// placement file in the same Post after a save that returned kNoError.
// Log (atlas.log, tag atlas:park / atlas:place): startup line, one line per park, unpark, refusal, error, save bracket,
// load and quit; per-item lines only with [Regions] Verbose=1. Status(): all counters.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Text;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.ActorSystems;
using Sims3.Gameplay.Autonomy;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Interactions;
using Sims3.Gameplay.Utilities;
using Sims3.SimIFace;

namespace Atlas
{
    // Registered by atlas.asi (freeze.cpp) only with [Regions] FreezeLeftBehind=1; the Place calls only with Placement=1.
    public static class ParkNative
    {
        // placement file of key (ParkCore.PlaceKey: 16 hex digits, '-', 8 hex digits): length read into the native buffer, -1 no file, -2 refused
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int PlaceLen(string key);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int PlaceChar(int index);
        // writes text (ASCII) through a temp file and a rename: 0 ok, else an error code
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int PlaceWrite(string key, string text);
        // deletes the file of key and its temp file: 0 (also when there was none), else an error code
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int PlaceDelete(string key);
    }

    public static class Park
    {
        public const string kVersion = "0.3.1-pk4";   // pk4: household and unknown scope never parked (G-633)
        const BindingFlags kInst = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;

        static bool sOn, sVerbose;
        internal static int sParkedCount;  // the hooks' fast path
        internal static bool sOwnWrite;     // our own SetHiddenFlags calls pass the hook unchanged
        static int sHooksOk, sHooksAll, sWaitMin = 60;
        static string sBracket = "not registered";
        static bool sInSave;
        static long sInSaveTicks;
        static string sResult, sCommand;
        static readonly FreezeCore.Limiter sLines = new FreezeCore.Limiter(5);

        sealed class Parked
        {
            public ulong Id; public Sim Sim; public long At;
            public uint Hidden0; public bool Foot0, Pie0; public int Aut0; public Dictionary<int, bool> Decay0;
            public Vector3 Pos0; public int Deferred, Insert0, Lod0, Aging0, Rehide0, Refoot0;
            public bool AutDone;  // the counter step is the one undo that is not idempotent
            public int AutSet;    // the counter value the park left (Aut0 + 1); a different live value is another writer
        }
        sealed class Ask { public ulong Id; public float Hours; public bool Check, Rehold, NoWait; public long Until; }

        static readonly Dictionary<ulong, Parked> sParked = new Dictionary<ulong, Parked>();
        static readonly Dictionary<ulong, Ask> sPending = new Dictionary<ulong, Ask>();
        static readonly Dictionary<ulong, ParkCore.Place> sWant = new Dictionary<ulong, ParkCore.Place>();  // id -> placement: park again after a save or reload
        static readonly Dictionary<ulong, long> sWantSaved = new Dictionary<ulong, long>();  // id -> game clock of the last save that held it parked
        static string sSaveId;  // the save-as name of the save in progress (the gate's LoadSaveFileInfo.ID), for the placement key
        // travel-save damage (docs/042 §13): id -> codes and vanilla values; a save guard for the game sDamageGuid until a
        // load repairs it. Kept across quit (it names a .sims3 already written); at most kPlaceMaxLines, dropped on repair.
        static readonly Dictionary<ulong, ParkCore.Place> sDamage = new Dictionary<ulong, ParkCore.Place>();
        static readonly Dictionary<ulong, int> sDamageSeq = new Dictionary<ulong, int>();  // id -> load count when recorded
        static ulong sDamageGuid;
        static int sLoadSeq;

        internal static int cParks, cUnparks, cRefused, cErrors, cInsert, cLod, cAging, cRehide, cRefoot, cDeferred, cDrift, cWaitTimeout,
            cSelected, cScope, cSaveUnpark, cSaveRepark, cHookErrors, cQuitDropped, cAgingTick, cGone, cRepie, cRedecay, cReaut,
            cOverlap, cRestoreMiss, cSaveRefused, cTravelUnchecked, cSaveFlagReset, cWishStale,
            cTravelForce, cTravelDamage, cDamageRepaired, cDamageWait, cDamageFull;

        static FieldInfo fAutCount, fQueueActor, fMotives;

        internal static void Say(string line) { Freeze.Say(line); }
        static void Verbose(string kind, string line) { if (sVerbose && sLines.Allow(kind)) Say("atlas:park v " + kind + " " + line); }
        static void Error(string step, ulong id, Exception e)
        {
            cErrors++;
            if (sLines.Allow("error " + step)) Say("atlas:park ERROR " + step + " sim " + id + ": " + e.GetType().Name + ": " + e.Message);
        }

        // ---- boot (from Freeze.Boot, after FZ-1's own hooks, still at tuning time) ----

        internal static void Boot(int verbose)
        {
            if (!AtlasNative.Has(AtlasNative.kFreeze)) return; // never call a missing internal call (icall-guard-check)
            int on, wait, place;
            try { on = FreezeNative.Switch("FrozenPark"); wait = FreezeNative.Switch("ParkWaitMin"); place = FreezeNative.Switch("Placement"); }
            catch (Exception) { return; }
            if (on != 1 && place != 1) { Say("atlas:park off (FrozenPark=" + on + ", Placement=" + place + ")"); return; }
            sVerbose = verbose == 1;
            if (wait > 0 && wait <= 1440) sWaitMin = wait;
            int checks = SelfCheck();
            if (checks == 0) return;
            if (on == 1)
            {
                Hook(typeof(InteractionQueue), "InsertInteraction", new Type[] { typeof(InteractionInstance), typeof(int) }, typeof(PkQueueHook), "InsertHook", "InsertOrig");
                Hook(typeof(Sims3.Gameplay.Abstracts.GameObject), "SetHiddenFlags", new Type[] { typeof(HiddenFlags) }, typeof(PkHiddenHook), "HiddenHook", "HiddenOrig");
                Hook(typeof(Autonomy), "get_IsSufficientlyOnScreenForHighLODSimulation", Type.EmptyTypes, typeof(PkLodHook), "LodHook", "LodOrig");
                Hook(typeof(AgingManager), "AddSimDescription", new Type[] { typeof(SimDescription) }, typeof(PkAgingHook), "AddHook", "AddOrig");
                // all four or none: a missing swap is a gap (the swapped ones stay in but act on nobody, nothing is parked)
                sOn = sHooksOk == sHooksAll;
                if (!sOn) Say("atlas:park off: hooks " + sHooksOk + "/" + sHooksAll + " (a refused swap leaves a bypass writer open), park commands refused");
            }
            // one handler for both: the park's undo / redo and the placement write after the save (Placement=1 works
            // without the park: it then re-holds only)
            string gate = SaveBracket.RegisterGate("park", 5, delegate(string kind, LoadSaveFileInfo info, bool travelling) { return Park.SaveGate(kind, info, travelling); });
            string handler = SaveBracket.Register("park", 15, delegate(string kind, bool travelling) { return Park.SavePreBoxed(kind, travelling); },
                delegate(object t, string kind, uint r) { Park.SavePostBoxed(t, kind, r); });
            sBracket = gate ?? handler ?? "ok";
            // without both a park would reach a .sims3
            if (sOn && sBracket != "ok") { sOn = false; Say("atlas:park off: save bracket " + sBracket + ", park commands refused"); }
            Placement.Boot(place);
            World.OnWorldLoadFinishedEventHandler += delegate { string e = ReadyCore.Guard("park load", delegate { OnLoadFinished(); }); if (e != null) AtlasNative.Say("atlas:park " + e); }; // in a try: docs/052 §4.1
            World.OnWorldQuitEventHandler += delegate { string e = ReadyCore.Guard("park quit", delegate { OnQuit(); }); if (e != null) AtlasNative.Say("atlas:park " + e); };
            Say("atlas:park " + (sOn ? "on" : "placement only") + " " + kVersion + " (FrozenPark=" + on + ", ParkWaitMin=" + sWaitMin + ", Placement=" + place + ", Verbose=" + verbose + "), hooks " + sHooksOk + "/" + sHooksAll
                + ", save bracket " + sBracket + " (gate 5, order 15), self-check PASS (" + checks + " checks)");
        }

        static void Hook(Type target, string method, Type[] args, Type hook, string repl, string stub)
        {
            sHooksAll++;
            string why = FreezeSwap.Patch(target, method, args, hook, repl, stub);
            if (why == null) { sHooksOk++; return; }
            Say("atlas:park hook-refused " + (target != null ? target.Name : "?") + "." + method + ": " + why);
        }

        static int SelfCheck()
        {
            int n = 0;
            try
            {
                if ((uint)HiddenFlags.Model != ParkCore.kModel) throw new InvalidOperationException("HiddenFlags.Model is " + (uint)HiddenFlags.Model);
                n++;
                fAutCount = typeof(Autonomy).GetField("mAutonomyDisabledCount", kInst);
                if (fAutCount == null || fAutCount.FieldType != typeof(int)) throw new InvalidOperationException("Autonomy.mAutonomyDisabledCount");
                n++;
                fQueueActor = typeof(InteractionQueue).GetField("mActor", kInst);
                if (fQueueActor == null || fQueueActor.FieldType != typeof(Sim)) throw new InvalidOperationException("InteractionQueue.mActor");
                n++;
                fMotives = typeof(Motives).GetField("mMotives", kInst);
                if (fMotives == null) throw new InvalidOperationException("Motives.mMotives");
                n++;
                if (!ParkCore.Safe(0, false, false, true) || ParkCore.Safe(1, false, false, true) || ParkCore.Hidden(0) != 1 || ParkCore.Hidden(6) != 7)
                    throw new InvalidOperationException("ParkCore rules");
                n++;
                if (ParkCore.Refuse(true, true, true, true, false, false, true, false) != "selected" || ParkCore.Refuse(true, false, true, false, false, false, true, false) != "unknown-scope"
                    || ParkCore.Refuse(true, true, true, false, false, false, true, false) != "household")
                    throw new InvalidOperationException("ParkCore refusal order");
                n++;
                if (ParkCore.HiddenRepair(3, 0) != 2 || ParkCore.HiddenRepair(3, 1) != 3 || ParkCore.RepairLeft("pie", 0, 0, true, false, false, false, false, 0, 0, new Dictionary<int, bool>()) != "pie")
                    throw new InvalidOperationException("ParkCore travel-damage repair");
                n++;
                return n;
            }
            catch (Exception e) { Say("atlas:park self-check FAIL after " + n + " checks: " + e.Message + ": feature off"); return 0; }
        }

        // ---- predicates for the hooks ----

        internal static bool IsParkedSim(Sim s)
        {
            if (s == null) return false;
            SimDescription d = s.SimDescription;
            Parked p;
            return d != null && sParked.TryGetValue(d.SimDescriptionId, out p) && ReferenceEquals(p.Sim, s);
        }
        internal static bool IsParkedDesc(SimDescription d) { return d != null && sParked.ContainsKey(d.SimDescriptionId); }
        internal static Sim QueueActor(object queue) { return fQueueActor != null ? fQueueActor.GetValue(queue) as Sim : null; }

        // a write of EA's on a parked Sim: becomes the value restored at unpark; returns the value to write now
        internal static uint DeferHidden(Sim s, uint wanted)
        {
            Parked p;
            if (!sParked.TryGetValue(s.SimDescription.SimDescriptionId, out p)) return wanted;
            p.Hidden0 = wanted; p.Deferred++; cDeferred++;
            Verbose("hidden", "sim " + p.Id + " EA wrote 0x" + wanted.ToString("X") + ", deferred");
            return ParkCore.Hidden(wanted);
        }

        // ---- scope (household rule) ----

        static string Why(SimDescription d)
        {
            bool known = d != null && d.IsValidDescription && d.Household != null && d.CreatedSim != null && ReferenceEquals(d.CreatedSim.SimDescription, d);
            Sim s = known ? d.CreatedSim : null;
            bool hidden = false;
            try { hidden = s != null && ((uint)s.GetHiddenFlags() & ParkCore.kModel) != 0; } catch (Exception) { known = false; }
            return ParkCore.Refuse(sOn, known, !known || Scope.HouseholdExempt(s), s != null && s == Sim.ActiveActor,
                d != null && sParked.ContainsKey(d.SimDescriptionId), d != null && sPending.ContainsKey(d.SimDescriptionId), s != null && s.InWorld, hidden);
        }

        static bool Safe(Sim s)
        {
            return ParkCore.Safe(s.InteractionQueue != null ? s.InteractionQueue.Count : 1, s.CurrentInteraction != null, s.IsRouting, s.Posture != null && ReferenceEquals(s.Posture, s.Standing));
        }

        static string Refuse(ulong id, string why)
        {
            cRefused++;
            string line = "atlas:park RESULT REFUSED park sim " + id + ": " + why;
            if (sLines.Allow("refused " + why)) Say(line);
            return line;
        }

        // ---- request, apply, undo ----

        // Asks for a hold + park of d (FZ-1 hold with the snapshot when check, auto release after hours > 0); applied at the
        // first safe point within ParkWaitMin sim-minutes. region names the placement line ("debug" for the command).
        public static string Request(SimDescription d, float hours, bool check, string region)
        {
            ulong id = d != null ? d.SimDescriptionId : 0;
            string why = Why(d);
            if (why == null && Freeze.IsHeld(d)) why = "already-held";
            if (why != null) return Refuse(id, why);
            Ask r = new Ask(); r.Id = id; r.Hours = hours; r.Check = check; r.Until = SimClock.CurrentTicks + SimClock.ConvertToTicks(sWaitMin, TimeUnit.Minutes);
            sPending[id] = r;
            ParkCore.Place w = new ParkCore.Place(); w.Sim = id; w.Region = ParkCore.Clean(region ?? "debug"); w.Left = SimClock.CurrentTicks; w.Parked = true;
            sWant[id] = w;
            string now = TryPark(r);
            if (now != null) return now;
            string line = "atlas:park RESULT PASS queued sim " + id + " (" + d.FullName + "): waiting for a safe point (max " + sWaitMin + " sim-minutes)";
            Say(line);
            return line;
        }

        // null while still waiting; else the result line (the request is gone)
        static string TryPark(Ask r)
        {
            SimDescription d = Freeze.FindDescPub(r.Id);
            string why = Why(d);
            if (why == "already-pending") why = null;  // this request itself
            if (why == null && r.Rehold && !Freeze.IsHeld(d)) why = "not-held";
            if (why != null) { sPending.Remove(r.Id); sWant.Remove(r.Id); return Refuse(r.Id, why); }
            if (!r.NoWait && !Safe(d.CreatedSim))
            {
                if (SimClock.CurrentTicks < r.Until) return null;
                sPending.Remove(r.Id); cWaitTimeout++;
                if (r.Rehold) return Refuse(r.Id, "wait-timeout (held, not parked)");
                sWant.Remove(r.Id);
                return Refuse(r.Id, "wait-timeout");
            }
            sPending.Remove(r.Id);
            string hold = r.Rehold ? "re-park" : Freeze.HoldTimed(d, r.Hours, r.Check);
            if (!r.Rehold && !hold.StartsWith("atlas:freeze RESULT PASS")) { sWant.Remove(r.Id); return Refuse(r.Id, "hold refused (" + hold + ")"); }
            string res = Apply(d);
            if (!res.StartsWith("atlas:park RESULT PASS") && !r.Rehold) Freeze.ReleaseFor(r.Id, "park-failed");
            return res;
        }

        static string Apply(SimDescription d)
        {
            Sim s = d.CreatedSim;
            ParkCore.Place dmg;
            if (sDamage.TryGetValue(d.SimDescriptionId, out dmg))  // the live values are not the vanilla ones the park would record
                return "atlas:park RESULT FAIL park sim " + d.SimDescriptionId + ": damage-pending " + dmg.Dmg + " (a travel save left it; the next load repairs it)";
            Parked p = new Parked(); p.Id = d.SimDescriptionId; p.Sim = s; p.At = SimClock.CurrentTicks;
            int fails = 0, motives = 0;
            try
            {
                p.Hidden0 = (uint)s.GetHiddenFlags();
                p.Foot0 = s.SimRoutingComponent != null && s.SimRoutingComponent.IsDynamicFootprintEnabled();
                p.Pie0 = s.DisablePieMenuOnSim;
                p.Aut0 = (int)fAutCount.GetValue(s.Autonomy);
                p.Decay0 = new Dictionary<int, bool>();
                foreach (DictionaryEntry e in (IDictionary)fMotives.GetValue(s.Motives)) { Motive m = e.Value as Motive; if (m != null) p.Decay0[(int)e.Key] = m.HasDecay; }
                p.Pos0 = s.Position;
            }
            catch (Exception e) { Error("park read", p.Id, e); return "atlas:park RESULT FAIL park sim " + p.Id + ": read " + e.GetType().Name; }
            p.Insert0 = cInsert; p.Lod0 = cLod; p.Aging0 = cAging; p.Rehide0 = cRehide; p.Refoot0 = cRefoot;
            sParked[p.Id] = p; sParkedCount = sParked.Count;  // from here the hooks act on it
            try { sOwnWrite = true; s.SetHiddenFlags((HiddenFlags)ParkCore.Hidden(p.Hidden0)); } catch (Exception e) { fails++; Error("park hide", p.Id, e); } finally { sOwnWrite = false; }
            try { if (s.SimRoutingComponent != null) s.SimRoutingComponent.DisableDynamicFootprint(); } catch (Exception e) { fails++; Error("park footprint", p.Id, e); }
            try { s.DisablePieMenuOnSim = true; } catch (Exception e) { fails++; Error("park pie", p.Id, e); }
            try { s.Autonomy.IncrementAutonomyDisabled(); p.AutDone = true; p.AutSet = (int)fAutCount.GetValue(s.Autonomy); } catch (Exception e) { fails++; Error("park autonomy", p.Id, e); }
            try
            {
                foreach (DictionaryEntry e in (IDictionary)fMotives.GetValue(s.Motives)) { Motive m = e.Value as Motive; if (m != null) { m.SetDecay(false); motives++; } }
            }
            catch (Exception e) { fails++; Error("park motives", p.Id, e); }
            try { AgingOffList(d); } catch (Exception e) { fails++; Error("park aging", p.Id, e); }
            if (fails > 0)
            {
                string undo = Unpark(p, "park-failed");
                return "atlas:park RESULT FAIL park sim " + p.Id + ": failed steps " + fails + ", undone (" + undo + ")";
            }
            cParks++;
            string line = "atlas:park RESULT PASS park sim " + p.Id + " (" + d.FullName + "): hidden flags 0x" + p.Hidden0.ToString("X") + " -> 0x" + ParkCore.Hidden(p.Hidden0).ToString("X")
                + ", footprint " + (p.Foot0 ? "on" : "off") + " -> off, pie menu " + (p.Pie0 ? "off" : "on") + " -> off, autonomy disabled " + p.Aut0 + " -> " + (p.Aut0 + 1)
                + ", motives frozen " + motives + ", at " + Pos(p.Pos0) + ", tick " + p.At;
            if (!sInSave || sLines.Allow("save-repark")) Say(line);
            return line;
        }

        // Every step in its own try; the line counts what failed. Position is never written: a move by other code is
        // reported (drift) and left as it is.
        static string Unpark(Parked p, string why)
        {
            sParked.Remove(p.Id); sParkedCount = sParked.Count;  // the hooks let it through from here
            Sim s = p.Sim;
            int fails = 0, motives = 0, autNow = -1;
            try { sOwnWrite = true; s.SetHiddenFlags((HiddenFlags)p.Hidden0); } catch (Exception e) { fails++; Error("unpark hide", p.Id, e); } finally { sOwnWrite = false; }
            try
            {
                if (s.SimRoutingComponent != null && s.SimRoutingComponent.IsDynamicFootprintEnabled() != p.Foot0)
                {
                    if (p.Foot0) s.SimRoutingComponent.EnableDynamicFootprint(); else s.SimRoutingComponent.DisableDynamicFootprint();
                }
            }
            catch (Exception e) { fails++; Error("unpark footprint", p.Id, e); }
            try { s.DisablePieMenuOnSim = p.Pie0; } catch (Exception e) { fails++; Error("unpark pie", p.Id, e); }
            try
            {
                // never below 0: a foreign decrement already took ours (logged as drift below)
                if (p.AutDone && (int)fAutCount.GetValue(s.Autonomy) > 0) s.Autonomy.DecrementAutonomyDisabled();
                p.AutDone = false; autNow = (int)fAutCount.GetValue(s.Autonomy);
            }
            catch (Exception e) { fails++; Error("unpark autonomy", p.Id, e); }
            try
            {
                foreach (DictionaryEntry e in (IDictionary)fMotives.GetValue(s.Motives))
                {
                    Motive m = e.Value as Motive; bool was;
                    if (m != null && p.Decay0.TryGetValue((int)e.Key, out was)) { m.SetDecay(was); motives++; }
                }
            }
            catch (Exception e) { fails++; Error("unpark motives", p.Id, e); }
            string miss = null;
            try { miss = RestoreMiss(p); } catch (Exception e) { miss = "read-back " + e.GetType().Name; }
            if (miss != null) { fails++; cRestoreMiss++; Say("atlas:park restore-miss sim " + p.Id + " (" + why + "): " + miss); }
            try
            {
                int near = 0;
                foreach (Sim o in Sims3.Gameplay.Queries.GetObjects<Sim>(s.Position, 0.4f)) if (o != null && o != s) near++;
                // shortcut: counted only, EA's own push-away of the dynamic footprint moves them [inferred]; act here if the queue shows stuck Sims
                if (near > 0) { cOverlap++; Say("atlas:park overlap sim " + p.Id + ": " + near + " Sims within 0.4 m at unpark (footprint on again)"); }
            }
            catch (Exception e) { Error("unpark overlap", p.Id, e); }
            float drift = -1;
            try { Vector3 v = s.Position - p.Pos0; drift = (float)Math.Sqrt(v.x * v.x + v.y * v.y + v.z * v.z); } catch (Exception e) { fails++; Error("unpark position", p.Id, e); }
            if (drift > 0.001f) { cDrift++; Say("atlas:park drift sim " + p.Id + ": moved " + drift.ToString("0.000") + " m while parked (left where it is)"); }
            if (autNow != p.Aut0 && autNow >= 0) { cDrift++; Say("atlas:park drift sim " + p.Id + ": autonomy disabled count " + autNow + ", was " + p.Aut0 + " at park (another writer)"); }
            cUnparks++;
            double hours = (SimClock.CurrentTicks - p.At) / (double)FreezeCore.kTicksPerHour;
            string line = "atlas:park RESULT " + (fails == 0 ? "PASS" : "FAIL") + " unpark sim " + p.Id + " (" + why + "): parked " + hours.ToString("0.00") + " h, hidden flags 0x" + p.Hidden0.ToString("X")
                + " (EA writes deferred " + p.Deferred + "), footprint " + (p.Foot0 ? "on" : "off") + ", pie menu " + (p.Pie0 ? "off" : "on") + ", autonomy disabled " + autNow
                + ", motives restored " + motives + ", drift " + (drift < 0 ? "?" : drift.ToString("0.000")) + " m, guard hits insert " + (cInsert - p.Insert0) + " lod " + (cLod - p.Lod0)
                + " aging " + (cAging - p.Aging0) + " rehide " + (cRehide - p.Rehide0) + " refoot " + (cRefoot - p.Refoot0) + (fails > 0 ? ", failed steps " + fails : "");
            if (why != "save" || fails > 0 || sLines.Allow("save-unpark")) Say(line);
            return line;
        }

        // after the unpark writes: every value read back against the value it must have now; null when all match
        static string RestoreMiss(Parked p)
        {
            Sim s = p.Sim;
            List<string> m = new List<string>();
            if ((uint)s.GetHiddenFlags() != p.Hidden0) m.Add("hidden 0x" + ((uint)s.GetHiddenFlags()).ToString("X") + " want 0x" + p.Hidden0.ToString("X"));
            if (s.SimRoutingComponent != null && s.SimRoutingComponent.IsDynamicFootprintEnabled() != p.Foot0) m.Add("footprint");
            if (s.DisablePieMenuOnSim != p.Pie0) m.Add("pie");
            int a = (int)fAutCount.GetValue(s.Autonomy);
            if (a != p.Aut0) m.Add("autonomy " + a + " want " + p.Aut0);
            foreach (DictionaryEntry e in (IDictionary)fMotives.GetValue(s.Motives))
            {
                Motive mo = e.Value as Motive; bool was;
                if (mo != null && p.Decay0.TryGetValue((int)e.Key, out was) && mo.HasDecay != was) m.Add("decay " + e.Key);
            }
            return m.Count == 0 ? null : string.Join(", ", m.ToArray());
        }

        // the park values against the live ones: a foreign write is adopted as the value restored at unpark (the last writer
        // wins, as without the park) and the park value is asserted again; each counted. Minute tick and save gate.
        static void Reassert(Parked p)
        {
            Sim s = p.Sim;
            if (((uint)s.GetHiddenFlags() & ParkCore.kModel) == 0)
            {
                cRehide++;
                p.Hidden0 = (uint)s.GetHiddenFlags();  // a write past the hook: it is what EA wanted
                sOwnWrite = true; try { s.SetHiddenFlags((HiddenFlags)ParkCore.Hidden(p.Hidden0)); } finally { sOwnWrite = false; }
                if (sLines.Allow("rehide")) Say("atlas:park rehide sim " + p.Id + ": shown past the hook, hidden again");
            }
            if (s.SimRoutingComponent != null && s.SimRoutingComponent.IsDynamicFootprintEnabled())
            {
                cRefoot++; p.Foot0 = true; s.SimRoutingComponent.DisableDynamicFootprint();
                if (sLines.Allow("refoot")) Say("atlas:park refoot sim " + p.Id + ": footprint turned on while parked (adopted), off again");
            }
            if (!s.DisablePieMenuOnSim)
            {
                cRepie++; p.Pie0 = false; s.DisablePieMenuOnSim = true;
                if (sLines.Allow("repie")) Say("atlas:park repie sim " + p.Id + ": pie menu turned on while parked (adopted), off again");
            }
            foreach (DictionaryEntry e in (IDictionary)fMotives.GetValue(s.Motives))
            {
                Motive m = e.Value as Motive;
                if (m == null || !m.HasDecay) continue;
                cRedecay++; p.Decay0[(int)e.Key] = true; m.SetDecay(false);
                if (sLines.Allow("redecay")) Say("atlas:park redecay sim " + p.Id + ": decay of motive " + e.Key + " turned on while parked (adopted), off again");
            }
            int a = (int)fAutCount.GetValue(s.Autonomy);
            if (p.AutDone && a != p.AutSet)
            {
                cReaut++; p.Aut0 += a - p.AutSet; p.AutSet = a;  // another writer's step stays when ours is undone
                if (sLines.Allow("reaut")) Say("atlas:park reaut sim " + p.Id + ": autonomy disabled count " + a + " (another writer, adopted: restore " + p.Aut0 + ")");
            }
        }

        // the live values equal what the park set: null, else what differs
        static string ParkMiss(Parked p)
        {
            Sim s = p.Sim;
            List<string> m = new List<string>();
            if (((uint)s.GetHiddenFlags() & ParkCore.kModel) == 0) m.Add("hidden");
            if (s.SimRoutingComponent != null && s.SimRoutingComponent.IsDynamicFootprintEnabled()) m.Add("footprint");
            if (!s.DisablePieMenuOnSim) m.Add("pie");
            if (p.AutDone && (int)fAutCount.GetValue(s.Autonomy) != p.AutSet) m.Add("autonomy");
            if (p.Aut0 < 0) m.Add("autonomy restore " + p.Aut0);
            foreach (DictionaryEntry e in (IDictionary)fMotives.GetValue(s.Motives)) { Motive mo = e.Value as Motive; if (mo != null && mo.HasDecay) m.Add("decay " + e.Key); }
            return m.Count == 0 ? null : string.Join(", ", m.ToArray());
        }

        static void AgingOffList(SimDescription d)
        {
            IList l = Freeze.AgingListPub();
            object st = d.AgingState;
            if (l == null || st == null || !l.Contains(st)) return;
            l.Remove(st);  // FZ-1 took it off at the hold; this is a re-add between its checks
            cAgingTick++;
            if (sLines.Allow("aging-tick")) Say("atlas:park aging-readd sim " + d.SimDescriptionId + ": back on the aging list while parked, taken off again");
        }

        // ---- the release side, called by Freeze ----

        // Freeze.ReleaseCore calls this first: a parked Sim is unparked before any hold step goes back. why "save" (the save
        // and export brackets) keeps the wish to park again; every other release ends it.
        internal static void BeforeRelease(ulong id, string why)
        {
            if (!sOn) return;
            Parked p;
            if (sParked.TryGetValue(id, out p))
            {
                try { Unpark(p, why); } catch (Exception e) { Error("unpark", id, e); }
                if (why == "save") cSaveUnpark++;
            }
            if (why != "save") { sWant.Remove(id); sWantSaved.Remove(id); sPending.Remove(id); }
        }

        // Freeze calls this after a hold went in again (export bracket, load re-hold): park again if wanted
        internal static void AfterRehold(ulong id, bool atLoad)
        {
            if (!sOn || sInSave || !sWant.ContainsKey(id) || sParked.ContainsKey(id) || sPending.ContainsKey(id)) return;
            Ask r = new Ask(); r.Id = id; r.Rehold = true; r.Until = SimClock.CurrentTicks + SimClock.ConvertToTicks(atLoad ? sWaitMin : 0, TimeUnit.Minutes);
            sPending[id] = r;
            string res = TryPark(r);
            if (res != null && res.StartsWith("atlas:park RESULT PASS")) cSaveRepark++;
        }

        // the RG-3 placement load: these Sims are parked again after their hold comes back
        internal static void WantAfterLoad(ParkCore.Place p) { if (sOn && p.Parked) { sWant[p.Sim] = p; sWantSaved[p.Sim] = SimClock.CurrentTicks; } }
        // the placement line of a held Sim: the park wish when there is one, else a plain hold (FZ-1 command)
        internal static ParkCore.Place PlaceOf(ulong id)
        {
            ParkCore.Place w, p = new ParkCore.Place(); p.Sim = id;
            if (sWant.TryGetValue(id, out w)) { p.Region = w.Region; p.Left = w.Left; p.Parked = true; }
            else { p.Region = "debug"; p.Left = Freeze.HeldSince(id); }
            ParkCore.Place d;
            if (sDamage.TryGetValue(id, out d)) { p.Dmg = d.Dmg; p.H0 = d.H0; p.P0 = d.P0; p.F0 = d.F0; p.A0 = d.A0; }
            return p;
        }

        // ---- save bracket (order 15) ----

        // gate order 5: refuses the save when a parked Sim cannot be restored exactly (its live values differ from the park
        // values after the adopt step); also keeps the save-as name for the placement key
        internal static uint SaveGate(string kind, LoadSaveFileInfo info, bool travelling)
        {
            sSaveId = info != null ? info.ID : null;
            bool refusable = info != null || kind == "travel-start";   // a trip refuses where its travel save could not (F7)
            if (refusable && DamagePending())
            {
                cSaveRefused++;
                foreach (ParkCore.Place d in sDamage.Values)
                    Say("atlas:park save-refused sim " + d.Sim + " (" + kind + "): damage-pending " + d.Dmg + " from a travel save; the next load repairs it");
                return SaveBracket.kRefuseCode;
            }
            foreach (Parked p in new List<Parked>(sParked.Values))
            {
                string miss;
                try { Reassert(p); miss = ParkMiss(p); } catch (Exception e) { miss = "read " + e.GetType().Name; }
                if (miss == null) continue;
                if (!refusable) { cTravelUnchecked++; Say("atlas:park save-unrefusable sim " + p.Id + " (" + kind + "): " + miss); continue; }
                cSaveRefused++;
                Say("atlas:park save-refused sim " + p.Id + " (" + kind + "): " + miss + "; the park cannot be undone exactly, EA's save failed dialog");
                return SaveBracket.kRefuseCode;
            }
            return 0;
        }

        internal static object SavePreBoxed(string kind, bool travelling)
        {
            sInSave = true; sInSaveTicks = SimClock.CurrentTicks;
            List<ulong> held = Freeze.HeldIds();
            int n = 0;
            foreach (Parked p in new List<Parked>(sParked.Values))
            {
                try { Unpark(p, "save"); n++; cSaveUnpark++; } catch (Exception e) { Error("save-unpark", p.Id, e); }
                if (travelling) TravelRestore(p, kind);  // also when the unpark threw: p keeps the recorded values
            }
            if (n > 0) Say("atlas:park " + kind + " unparked " + n + " before the native save");
            return held;
        }

        // A travel save cannot be refused (SaveBracket), so the vanilla values are written again directly, whatever the
        // unpark did, and read back. What still differs is damage in this .sims3: logged with its codes, kept as a save
        // guard (normal saves of this game refused) and in the placement file, repaired at the next load.
        static void TravelRestore(Parked p, string kind)
        {
            Sim s = p.Sim;
            cTravelForce++;
            try { sOwnWrite = true; s.SetHiddenFlags((HiddenFlags)p.Hidden0); } catch (Exception e) { Error("travel hide", p.Id, e); } finally { sOwnWrite = false; }
            try { s.DisablePieMenuOnSim = p.Pie0; } catch (Exception e) { Error("travel pie", p.Id, e); }
            try { if (s.SimRoutingComponent != null) { if (p.Foot0) s.SimRoutingComponent.EnableDynamicFootprint(); else s.SimRoutingComponent.DisableDynamicFootprint(); } }
            catch (Exception e) { Error("travel footprint", p.Id, e); }
            try { AutTo(s, p.Aut0); p.AutDone = false; } catch (Exception e) { Error("travel autonomy", p.Id, e); }
            try
            {
                foreach (DictionaryEntry e in (IDictionary)fMotives.GetValue(s.Motives))
                { Motive m = e.Value as Motive; bool was; if (m != null && p.Decay0.TryGetValue((int)e.Key, out was)) m.SetDecay(was); }
            }
            catch (Exception e) { Error("travel motives", p.Id, e); }
            string dmg;
            try
            {
                dmg = ParkCore.Damage(p.Hidden0, (uint)s.GetHiddenFlags(), p.Pie0, s.DisablePieMenuOnSim, s.SimRoutingComponent != null, p.Foot0,
                    s.SimRoutingComponent != null && s.SimRoutingComponent.IsDynamicFootprintEnabled(), p.Aut0, (int)fAutCount.GetValue(s.Autonomy), p.Decay0, LiveDecay(s));
            }
            catch (Exception e) { dmg = "hidden pie footprint autonomy"; Error("travel read-back", p.Id, e); }  // unread = all suspect
            if (dmg.Length == 0) return;
            ParkCore.Place d = new ParkCore.Place(); d.Sim = p.Id; d.Region = "travel"; d.Left = SimClock.CurrentTicks; d.Parked = false;
            d.Dmg = dmg; d.H0 = p.Hidden0; d.P0 = p.Pie0; d.F0 = p.Foot0; d.A0 = p.Aut0;
            cTravelDamage++;
            Say("atlas:park travel-damage sim " + p.Id + " (" + kind + "): " + dmg + "; in this .sims3, normal saves refused until the next load repairs it");
            AddDamage(d);
        }

        // the autonomy-disabled count to a value: EA's own steps first, the field itself only when they do not get there
        static void AutTo(Sim s, int want)
        {
            if (want < 0) return;
            for (int i = 0; i < 32; i++)
            {
                int a = (int)fAutCount.GetValue(s.Autonomy);
                if (a == want) return;
                if (a > want) s.Autonomy.DecrementAutonomyDisabled(); else s.Autonomy.IncrementAutonomyDisabled();
            }
            if ((int)fAutCount.GetValue(s.Autonomy) != want) fAutCount.SetValue(s.Autonomy, want);
        }

        static Dictionary<int, bool> LiveDecay(Sim s)
        {
            Dictionary<int, bool> r = new Dictionary<int, bool>();
            foreach (DictionaryEntry e in (IDictionary)fMotives.GetValue(s.Motives)) { Motive m = e.Value as Motive; if (m != null) r[(int)e.Key] = m.HasDecay; }
            return r;
        }

        static void AddDamage(ParkCore.Place d)
        {
            ulong guid = 0;
            try { guid = LoadSaveManager.GetCurrentGameGuid(); } catch (Exception) { }
            if (sDamage.Count > 0 && guid != sDamageGuid) { Say("atlas:park damage dropped " + sDamage.Count + ": another game (its placement file still names them)"); sDamage.Clear(); sDamageSeq.Clear(); }
            sDamageGuid = guid;
            ParkCore.Place old;
            if (sDamage.TryGetValue(d.Sim, out old))
            {
                foreach (string c in old.Dmg.Split(' ')) if (c.Length > 0 && !ParkCore.HasCode(d.Dmg, c)) d.Dmg += " " + c;
                d.H0 = old.H0; d.P0 = old.P0; d.F0 = old.F0; d.A0 = old.A0;  // the vanilla values stay the first recorded
            }
            else if (sDamage.Count >= ParkCore.kPlaceMaxLines) { cDamageFull++; Say("atlas:park damage list full (" + sDamage.Count + "), sim " + d.Sim + " not kept"); return; }
            sDamage[d.Sim] = d; sDamageSeq[d.Sim] = sLoadSeq;
        }

        // from the placement file at a cold load (Placement.OnLoad, before this load's repair): the damage that save holds
        internal static void DamageFromFile(ParkCore.Place p)
        {
            if (string.IsNullOrEmpty(p.Dmg)) return;
            AddDamage(p); sDamageSeq[p.Sim] = sLoadSeq;  // OnLoadFinished counts this load next: repaired by it
        }

        static bool DamagePending()
        {
            if (sDamage.Count == 0) return false;
            try { return LoadSaveManager.GetCurrentGameGuid() == sDamageGuid; } catch (Exception) { return true; }
        }

        internal static List<ParkCore.Place> DamageList() { return new List<ParkCore.Place>(sDamage.Values); }

        // after a load (never in the session that wrote the damage: that .sims3 is already on disk): only the park's own
        // direction is undone (ParkCore.RepairLeft), then read back; a Sim not in this world waits for a later load or tick
        static void RepairDamage(string when)
        {
            if (sDamage.Count == 0 || !DamagePending()) return;
            foreach (ParkCore.Place d in new List<ParkCore.Place>(sDamage.Values))
            {
                int seq;
                if (sDamageSeq.TryGetValue(d.Sim, out seq) && seq >= sLoadSeq) continue;
                try
                {
                    SimDescription desc = Freeze.FindDescPub(d.Sim);
                    Sim s = desc != null ? desc.CreatedSim : null;
                    if (s == null) { cDamageWait++; if (sLines.Allow("damage-wait")) Say("atlas:park damage-wait sim " + d.Sim + " (" + when + "): " + d.Dmg + ", no Sim object in this world yet"); continue; }
                    if (ParkCore.HasCode(d.Dmg, "hidden"))
                    {
                        uint h = (uint)s.GetHiddenFlags(), w = ParkCore.HiddenRepair(h, d.H0);
                        if (w != h) { sOwnWrite = true; try { s.SetHiddenFlags((HiddenFlags)w); } finally { sOwnWrite = false; } }
                    }
                    if (ParkCore.HasCode(d.Dmg, "pie") && s.DisablePieMenuOnSim && !d.P0) s.DisablePieMenuOnSim = false;
                    if (ParkCore.HasCode(d.Dmg, "footprint") && d.F0 && s.SimRoutingComponent != null && !s.SimRoutingComponent.IsDynamicFootprintEnabled()) s.SimRoutingComponent.EnableDynamicFootprint();
                    if (ParkCore.HasCode(d.Dmg, "autonomy"))
                        for (int i = ParkCore.AutRepairSteps((int)fAutCount.GetValue(s.Autonomy), d.A0); i > 0; i--) s.Autonomy.DecrementAutonomyDisabled();
                    Dictionary<int, bool> want = ParkCore.DecayCodes(d.Dmg);
                    foreach (DictionaryEntry e in (IDictionary)fMotives.GetValue(s.Motives))
                    { Motive m = e.Value as Motive; bool v; if (m != null && want.TryGetValue((int)e.Key, out v) && v && !m.HasDecay) m.SetDecay(true); }
                    string left = ParkCore.RepairLeft(d.Dmg, (uint)s.GetHiddenFlags(), d.H0, s.DisablePieMenuOnSim, d.P0, s.SimRoutingComponent != null,
                        s.SimRoutingComponent != null && s.SimRoutingComponent.IsDynamicFootprintEnabled(), d.F0, (int)fAutCount.GetValue(s.Autonomy), d.A0, LiveDecay(s));
                    if (left.Length > 0) { if (sLines.Allow("damage-left")) Say("atlas:park damage-repair-failed sim " + d.Sim + " (" + when + "): " + left + " still differs, saves stay refused"); continue; }
                    sDamage.Remove(d.Sim); sDamageSeq.Remove(d.Sim); cDamageRepaired++;
                    Say("atlas:park damage-repaired sim " + d.Sim + " (" + when + "): " + d.Dmg);
                }
                catch (Exception e) { Error("damage-repair", d.Sim, e); }
            }
        }

        internal static void SavePostBoxed(object token, string kind, uint result)
        {
            sInSave = false;
            List<ulong> held = token as List<ulong> ?? new List<ulong>();
            try { Placement.AfterSave(held, kind, result, sSaveId); } catch (Exception e) { Error("place-write", 0, e); }
            sSaveId = null;
            if (result == 0) foreach (ulong id in held) if (sWant.ContainsKey(id)) sWantSaved[id] = SimClock.CurrentTicks;
            int want = 0, ok = 0;
            foreach (ulong id in held)
            {
                if (!sWant.ContainsKey(id)) continue;
                want++;
                try
                {
                    // no safe-point wait: the Sim did not run between Pre and Post (EA's save body runs no sim update) [inferred]
                    Ask r = new Ask(); r.Id = id; r.Rehold = true; r.NoWait = true; r.Until = SimClock.CurrentTicks;
                    sPending[id] = r;
                    string res = TryPark(r);
                    if (res != null && res.StartsWith("atlas:park RESULT PASS")) { ok++; cSaveRepark++; }
                }
                catch (Exception e) { Error("save-repark", id, e); }
            }
            if (want > 0) Say("atlas:park " + kind + " parked again " + ok + "/" + want + " after the native save (result " + result + ")");
        }

        // ---- the minute tick ----

        static void OnLoadFinished()
        {
            sLines.Reset(); sInSave = false; sLoadSeq++;
            RepairDamage("load");  // after Placement.OnLoad (Freeze's handler runs first) added the file's damage
            // a wish kept from this session stands only for the save that held it: same game clock as that save
            foreach (KeyValuePair<ulong, long> w in new List<KeyValuePair<ulong, long>>(sWantSaved))
            {
                if (w.Value == SimClock.CurrentTicks) continue;
                sWantSaved.Remove(w.Key); sWant.Remove(w.Key); cWishStale++;
                Say("atlas:park wish dropped sim " + w.Key + ": saved at tick " + w.Value + ", loaded at " + SimClock.CurrentTicks + " (another save)");
            }
            AlarmManager.Global.AddAlarmRepeating(1f, TimeUnit.Minutes, Tick, 1f, TimeUnit.Minutes, "Atlas park tick", AlarmType.NeverPersisted, null);
        }

        static void Tick()
        {
            // the save's Post always runs (SaveBracket); a flag still set here means an EA body that never returned to us
            if (sInSave) { sInSave = false; cSaveFlagReset++; Say("atlas:park save-flag reset: save of tick " + sInSaveTicks + " never reached its Post"); }
            if (sDamage.Count > 0) RepairDamage("tick");  // a Sim instantiated after the load
            if (sParkedCount == 0 && sPending.Count == 0) return;
            foreach (Parked p in new List<Parked>(sParked.Values))
            {
                try
                {
                    SimDescription d = p.Sim != null ? p.Sim.SimDescription : null;
                    if (p.Sim != null && p.Sim == Sim.ActiveActor) { cSelected++; Say("atlas:park selected sim " + p.Id + ": parked Sim selected, released"); Freeze.ReleaseFor(p.Id, "selected"); continue; }
                    if (d == null || !d.IsValidDescription) { Drop(p.Id, "description disposed while parked"); continue; }
                    if (!Freeze.IsHeld(d)) { Unpark(p, "hold-gone"); sWant.Remove(p.Id); sWantSaved.Remove(p.Id); continue; }  // never parked without its hold
                    if (d.Household == null || Scope.HouseholdExempt(p.Sim) || d.CreatedSim != p.Sim)
                    { cScope++; Say("atlas:park scope sim " + p.Id + ": now household or unknown scope (or another Sim object), released"); Freeze.ReleaseFor(p.Id, "scope-changed"); continue; }
                    Reassert(p);
                    AgingOffList(d);
                }
                catch (Exception e) { Error("tick", p.Id, e); }
            }
            foreach (Ask r in new List<Ask>(sPending.Values))
            {
                try { string res = TryPark(r); if (res != null) { sResult = res; sCommand = "park"; } }
                catch (Exception e) { sPending.Remove(r.Id); Error("tick request", r.Id, e); }
            }
        }

        // leak rule: everything dropped at quit, sizes in the line; the wish to park stays for an in-session reload of the
        // same save (FZ-1 keeps the hold ids the same way, Freeze.OnQuit)
        static void OnQuit()
        {
            int parked = sParked.Count, pending = sPending.Count;
            cQuitDropped += parked + pending;
            sParked.Clear(); sParkedCount = 0; sPending.Clear(); sInSave = false; sProbeNpc = null;
            // a wish no save ever held is dropped: an in-session reload loads a save without that park
            foreach (ulong id in new List<ulong>(sWant.Keys)) if (!sWantSaved.ContainsKey(id)) sWant.Remove(id);
            if (parked + pending + sWant.Count + sDamage.Count > 0)
                Say("atlas:park quit: parked " + parked + " dropped, pending " + pending + " dropped, park wish kept for " + sWant.Count + " (next load of the same save), damage kept " + sDamage.Count + " (repaired at the next load)");
        }

        // FZ-1 cleared its re-hold list (another save or world): the wishes go with it
        internal static void ForgetWishes() { sWant.Clear(); sWantSaved.Clear(); }

        // leak rule: a Sim whose description was disposed is dropped with nothing written to it (Freeze.DropGone does the
        // same with the hold); counted in "gone"
        internal static void Drop(ulong id, string why)
        {
            bool had = sParked.Remove(id) | sPending.Remove(id) | sWant.Remove(id) | sWantSaved.Remove(id);
            sParkedCount = sParked.Count;
            if (!had) return;
            cGone++;
            Say("atlas:park gone-dropped sim " + id + ": " + why + ", park dropped (nothing written)");
        }

        // ---- commands (debug and test) ----

        // "park <who> [hours]" (hold + park at the first safe point, check armed, auto release after hours), "unpark <who|all>"
        // (= the release of the hold), "status". who = auto | sim id | first name.
        public static string Command(string text)
        {
            string[] w = (text ?? "").Trim().Split(' ');
            sCommand = w[0];
            string r;
            try { r = Run(w); }
            catch (Exception e) { Error("command " + w[0], 0, e); r = "atlas:park RESULT FAIL " + w[0] + ": " + e.GetType().Name + ": " + e.Message; }
            sResult = r;
            return r;
        }

        static string Run(string[] w)
        {
            if (w[0] == "status") return Status();
            if (!sOn) return Refuse(0, "off");
            if (w[0] == "park")
            {
                SimDescription d = Freeze.PickPub(w.Length > 1 ? w[1] : "auto");
                if (d == null) return Refuse(0, "no-candidate");
                float hours = 0;
                if (w.Length > 2 && !float.TryParse(w[2], out hours)) return "atlas:park RESULT FAIL bad hours " + w[2];
                return Request(d, hours, true, "debug");
            }
            if (w[0] == "unpark")
            {
                if (w.Length > 1 && w[1] == "all") { string last = "atlas:park RESULT PASS unpark none parked"; foreach (ulong id in new List<ulong>(sParked.Keys)) last = Freeze.ReleaseFor(id, "command"); return last; }
                foreach (Parked p in sParked.Values)
                    if (w.Length < 2 || w[1] == "auto" || w[1] == p.Id.ToString() || (p.Sim != null && p.Sim.SimDescription.FirstName == w[1])) return Freeze.ReleaseFor(p.Id, "command");
                return "atlas:park RESULT REFUSED unpark: no parked Sim matches";
            }
            if (w[0] == "probe" && w.Length > 1) return Probe(w);
            return "atlas:park RESULT FAIL unknown command " + w[0] + " (park, unpark, probe, status)";
        }

        // test probes (s3 queue atlas-frozen-park-1126), on the first parked Sim:
        //   probe social <EA social>  the nearest NPC (not of the active household, in the world) is given EA's social
        //                             aimed at the parked Sim, user-directed as a player would; State.probeNpcQueue shows it drain
        //   probe select              PlumbBob.SelectActor on the parked Sim (the portrait click's call): the minute tick and
        //                             FZ-1's selection listener must release it at once
        static Sim sProbeNpc;
        static string Probe(string[] w)
        {
            Parked p = null;
            foreach (Parked x in sParked.Values) { p = x; break; }
            if (p == null || p.Sim == null) return "atlas:park RESULT REFUSED probe: nothing parked";
            if (w[1] == "select")
            {
                bool ok = Sims3.Gameplay.Core.PlumbBob.SelectActor(p.Sim);
                string line = "atlas:park probe select sim " + p.Id + ": SelectActor " + ok + ", parked now " + IsParkedDesc(p.Sim.SimDescription);
                Say(line);
                return (ok ? "atlas:park RESULT PASS " : "atlas:park RESULT FAIL ") + line.Substring(11);
            }
            if (w[1] == "social" && w.Length > 2)
            {
                Sim npc = null; float best = float.MaxValue;
                foreach (Sim s in Sims3.Gameplay.Queries.GetObjects<Sim>())
                {
                    if (s == null || !s.InWorld || s.Household == Household.ActiveHousehold || s.IsSelectable || s.SimDescription == null || !s.SimDescription.IsHuman || !s.SimDescription.TeenOrAbove) continue;
                    float d = (s.Position - p.Sim.Position).LengthSqr();
                    if (d < best) { best = d; npc = s; }
                }
                if (npc == null) return "atlas:park RESULT REFUSED probe social: no NPC in the world";
                InteractionInstance i = new Sims3.Gameplay.Socializing.SocialInteractionA.Definition(w[2], new string[0], null, false)
                    .CreateInstance(p.Sim, npc, new InteractionPriority(InteractionPriorityLevel.UserDirected), false, true);
                bool queued = npc.InteractionQueue.Add(i);
                sProbeNpc = npc;
                string line = "atlas:park probe social " + w[2] + " npc " + npc.SimDescription.SimDescriptionId + " (" + npc.FullName + ", " + Math.Sqrt(best).ToString("0") + " m) at sim " + p.Id + ": queued " + queued;
                Say(line);
                return (queued ? "atlas:park RESULT PASS " : "atlas:park RESULT FAIL ") + line.Substring(11);
            }
            return "atlas:park RESULT FAIL probe: select | social <name>";
        }

        public static Dictionary<string, object> State()
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            r["on"] = sOn; r["parked"] = sParkedCount; r["pending"] = sPending.Count; r["want"] = sWant.Count;
            r["command"] = sCommand ?? ""; r["result"] = sResult ?? "";
            r["pass"] = sResult != null && sResult.StartsWith("atlas:park RESULT PASS");
            r["failed"] = sResult != null && (sResult.StartsWith("atlas:park RESULT FAIL") || sResult.StartsWith("atlas:park RESULT REFUSED"));
            r["parks"] = cParks; r["unparks"] = cUnparks; r["insertBlocked"] = cInsert; r["drift"] = cDrift; r["errors"] = cErrors; r["hookErrors"] = cHookErrors;
            r["placeLoaded"] = Placement.cLoaded; r["placeWritten"] = Placement.cWritten; r["selected"] = cSelected; r["restoreMiss"] = cRestoreMiss;
            r["adopted"] = cRehide + cRefoot + cRepie + cRedecay + cReaut; r["saveRefused"] = cSaveRefused;
            r["damage"] = sDamage.Count; r["travelForced"] = cTravelForce; r["travelDamage"] = cTravelDamage; r["damageRepaired"] = cDamageRepaired;
            Sim n = sProbeNpc;
            bool live = n != null && n.InWorld && n.InteractionQueue != null;
            r["probeNpc"] = live; r["probeNpcQueue"] = live ? n.InteractionQueue.Count : -1; r["probeNpcRouting"] = live && n.IsRouting;
            return r;
        }

        public static string Status()
        {
            string s = "atlas:park status: on " + sOn + ", hooks " + sHooksOk + "/" + sHooksAll + ", save bracket " + sBracket + ", parked " + sParkedCount + ", pending " + sPending.Count + ", want " + sWant.Count
                + ", parks " + cParks + ", unparks " + cUnparks + ", refused " + cRefused + " (wait-timeout " + cWaitTimeout + "), errors " + cErrors + ", hook errors " + cHookErrors
                + ", guard hits insert " + cInsert + " lod " + cLod + " aging " + cAging + ", hidden writes deferred " + cDeferred + ", rehide " + cRehide + ", refoot " + cRefoot + ", aging re-adds " + cAgingTick
                + ", repie " + cRepie + ", redecay " + cRedecay + ", reaut " + cReaut + ", drift " + cDrift + ", restore misses " + cRestoreMiss + ", overlap " + cOverlap + ", selected " + cSelected + ", scope " + cScope + ", gone " + cGone
                + ", save refused " + cSaveRefused + " unrefusable " + cTravelUnchecked + ", travel forced " + cTravelForce + " damage " + cTravelDamage + " pending " + sDamage.Count + " repaired " + cDamageRepaired + " waits " + cDamageWait + " full " + cDamageFull + ", save flag reset " + cSaveFlagReset + ", stale wishes " + cWishStale + ", save unpark " + cSaveUnpark + " re-park " + cSaveRepark + ", quit dropped " + cQuitDropped
                + ", " + Placement.Status() + ", suppressed lines: " + sLines.Summary();
            Say(s);
            return s;
        }

        static string Pos(Vector3 v) { return "(" + v.x.ToString("0.00") + ", " + v.y.ToString("0.00") + ", " + v.z.ToString("0.00") + ")"; }

        // check items (Freeze.Snap, park on): what the park changes must be back at release
        internal static void SnapInto(Dictionary<string, Freeze.Item> s, Sim sim)
        {
            if (!sOn || sim == null) return;
            Vector3 v = sim.Position;
            Freeze.ValPub(s, "park/pos", v.x.ToString("0.000") + "," + v.y.ToString("0.000") + "," + v.z.ToString("0.000"));
            Freeze.ValPub(s, "park/lot", sim.LotCurrent != null ? sim.LotCurrent.LotId.ToString() : "none");
            Freeze.ValPub(s, "park/hidden", ((uint)sim.GetHiddenFlags()).ToString("X"));
            Freeze.ValPub(s, "park/footprint", (sim.SimRoutingComponent != null && sim.SimRoutingComponent.IsDynamicFootprintEnabled()).ToString());
            Freeze.ValPub(s, "park/pie", sim.DisablePieMenuOnSim.ToString());
            Freeze.ValPub(s, "park/autonomyDisabled", fAutCount != null ? fAutCount.GetValue(sim.Autonomy).ToString() : "?");
            Freeze.ValPub(s, "park/queue", sim.InteractionQueue != null ? sim.InteractionQueue.Count.ToString() : "?");
            if (fMotives != null)
                foreach (DictionaryEntry e in (IDictionary)fMotives.GetValue(sim.Motives)) { Motive m = e.Value as Motive; if (m != null) Freeze.ValPub(s, "park/decay/" + e.Key, m.HasDecay.ToString()); }
        }
    }

    // ---- RG-3 placement file (docs/022 §6.3 step 3, G-203): which Sims are held, so a cold load holds them again ----
    // <Documents>\Electronic Arts\The Sims 3\ts3native\atlas\<game guid>.place.jsonl, written after every save that
    // returned kNoError (never in the .sims3). Read at the load: only when it is this world and the game clock equals the
    // clock written at the save (ParkCore.PlaceRead), else ignored and logged (a later save without the mod, an older save).
    public static class Placement
    {
        static bool sOn;
        internal static int cLoaded, cWritten, cWriteFail, cStale, cNone, cBad;
        static string sLast = "none";

        internal static void Boot(int on) { sOn = on == 1 && AtlasNative.Has(AtlasNative.kPlace); if (on == 1 && !sOn) Park.Say("atlas:place off: " + AtlasNative.Missing(AtlasNative.kPlace)); }

        static string LoadedSaveId()
        {
            try { using (LoadSaveFileInfo info = LoadSaveManager.GetCurrentSaveGameInfo()) return info != null ? info.ID ?? "" : ""; } catch (Exception) { return ""; }
        }
        static string Key(string saveId) { return ParkCore.PlaceKey(LoadSaveManager.GetCurrentGameGuid(), saveId); }
        static string WorldName() { try { return World.GetWorldFileName() ?? ""; } catch (Exception) { return ""; } }

        internal static void AfterSave(List<ulong> held, string kind, uint result, string saveId)
        {
            if (!AtlasNative.Has(AtlasNative.kPlace)) return; // never call a missing internal call (icall-guard-check)
            if (!sOn) return;
            if (result != 0) { Park.Say("atlas:place write skipped " + kind + ": save result " + result); return; }
            List<ParkCore.Place> lines = new List<ParkCore.Place>();
            foreach (ulong id in held)
            {
                if (lines.Count == ParkCore.kPlaceMaxLines) break;
                lines.Add(Park.PlaceOf(id));
            }
            // damage of a Sim no longer held: a line that only repairs (region "damage", never held again at the load)
            foreach (ParkCore.Place d in Park.DamageList())
            {
                if (lines.Count == ParkCore.kPlaceMaxLines || held.Contains(d.Sim)) continue;
                ParkCore.Place q = new ParkCore.Place(); q.Sim = d.Sim; q.Region = "damage"; q.Left = d.Left; q.Parked = false;
                q.Dmg = d.Dmg; q.H0 = d.H0; q.P0 = d.P0; q.F0 = d.F0; q.A0 = d.A0; lines.Add(q);
            }
            string save = saveId ?? LoadedSaveId();
            string key = Key(save), text = ParkCore.PlaceText(WorldName(), save, SimClock.CurrentTicks, lines);
            // nobody held: no file (an old one of this save would name Sims that are free now)
            int rc = lines.Count == 0 ? ParkNative.PlaceDelete(key) : ParkNative.PlaceWrite(key, text);
            if (rc == 0) cWritten++; else cWriteFail++;
            Park.Say("atlas:place write " + kind + " key=" + key + " sims=" + lines.Count + " ticks=" + SimClock.CurrentTicks + " rc=" + rc);
        }

        // at load, after FZ-1 set its re-hold key: the ids to hold again (and park when FrozenPark=1)
        internal static List<ulong> OnLoad()
        {
            if (!AtlasNative.Has(AtlasNative.kPlace)) return new List<ulong>(); // never call a missing internal call (icall-guard-check)
            List<ulong> ids = new List<ulong>();
            if (!sOn) return ids;
            string save = LoadedSaveId(), key = Key(save);
            int n = ParkNative.PlaceLen(key);
            if (n == -1) { cNone++; sLast = "none"; Park.Say("atlas:place load key=" + key + " status=none sims=0"); return ids; }
            if (n < 0) { cBad++; sLast = "refused"; Park.Say("atlas:place load key=" + key + " status=refused sims=0"); return ids; }
            StringBuilder b = new StringBuilder(n);
            for (int i = 0; i < n; i++) b.Append((char)ParkNative.PlaceChar(i));
            List<ParkCore.Place> lines;
            string why = ParkCore.PlaceRead(b.ToString(), WorldName(), save, SimClock.CurrentTicks, out lines);
            if (why != null) { if (why == "stale") cStale++; else cBad++; sLast = why; Park.Say("atlas:place load key=" + key + " status=" + why + " sims=0 (file ignored)"); return ids; }
            foreach (ParkCore.Place p in lines)
            {
                Park.DamageFromFile(p);
                if (p.Region == "damage") continue;  // a repair line, not a hold
                ids.Add(p.Sim); Park.WantAfterLoad(p);
            }
            cLoaded++; sLast = "ok";
            Park.Say("atlas:place load key=" + key + " status=ok sims=" + ids.Count);
            return ids;
        }

        internal static string Status()
        {
            return "placement " + (sOn ? "on" : "off") + " (last " + sLast + ", loaded " + cLoaded + ", written " + cWritten + ", write failed " + cWriteFail + ", stale " + cStale + ", none " + cNone + ", bad " + cBad + ")";
        }
    }

    // ---- hook classes (bodies swapped onto the game methods; each *Orig receives the original) ----

    public class PkQueueHook
    {
        public bool InsertHook(InteractionInstance entry, int index)
        {
            if (Park.sParkedCount != 0)
            {
                bool parked = false;
                try { Sim a = Park.QueueActor(this); parked = a != null && a != Sim.ActiveActor && Park.IsParkedSim(a); }
                catch (Exception) { Park.cHookErrors++; }
                if (parked)
                {
                    Park.cInsert++;
                    try { if (entry != null) entry.CallCallbackOnFailure(entry.InstanceActor); } catch (Exception) { Park.cHookErrors++; }
                    return false;  // EA's own refusal path when the entry's Test fails
                }
            }
            return InsertOrig(entry, index);
        }
        public bool InsertOrig(InteractionInstance entry, int index) { return false; }
    }

    public class PkHiddenHook
    {
        public void HiddenHook(HiddenFlags f)
        {
            if (Park.sParkedCount != 0 && !Park.sOwnWrite)
            {
                uint write = (uint)f;
                try { Sim s = (object)this as Sim; if (s != null && s != Sim.ActiveActor && Park.IsParkedSim(s)) write = Park.DeferHidden(s, (uint)f); }
                catch (Exception) { Park.cHookErrors++; }
                HiddenOrig((HiddenFlags)write);
                return;
            }
            HiddenOrig(f);
        }
        public void HiddenOrig(HiddenFlags f) { }
    }

    public class PkLodHook
    {
        public bool LodHook()
        {
            if (Park.sParkedCount != 0)
            {
                bool parked = false;
                try { Sim a = ((Autonomy)(object)this).Actor; parked = a != null && a != Sim.ActiveActor && Park.IsParkedSim(a); }
                catch (Exception) { Park.cHookErrors++; }
                if (parked) { Park.cLod++; return false; }  // EA's low-LOD path; no field of the autonomy object is written
            }
            return LodOrig();
        }
        public bool LodOrig() { return false; }
    }

    public class PkAgingHook
    {
        public AgingState AddHook(SimDescription d)
        {
            if (Park.sParkedCount != 0)
            {
                bool parked = false;
                try { parked = d != null && d.AgingState != null && Park.IsParkedDesc(d); }
                catch (Exception) { Park.cHookErrors++; }
                if (parked) { Park.cAging++; return d.AgingState; }  // EA's answer for a listed Sim, without the listing
            }
            return AddOrig(d);
        }
        public AgingState AddOrig(SimDescription d) { return null; }
    }
}
