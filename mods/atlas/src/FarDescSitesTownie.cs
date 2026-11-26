// Class (b) pick sites of the far description store, townie-pool group (docs/045 §8.2). See FarDescSites.cs for the
// rules. A stored Sim's household has no home lot and is not special (pin rules), so every stored Sim is a townie and
// every stored household a townie household: each pool here is EA's resident townie pool plus the stored Sims (or
// households) a superset facet filter lets through (FarDescRulesTownie). Resident order first, stored in store order.
// Every swap takes EA's own body while nothing is stored. No swapped body yields [inferred: the bodies and what they
// call (Instantiate, AcquireOccupation, PromoteSim, interaction queues, Role.CreateRole, VirtualMoveIn) hold no sleep].
//
//   AllTownieSimDescriptions(predicate)  narrowed for two predicates only (ShowStage.ValidPerformer,
//       RoommateManager.CanBeRoommate): both callers draw one Sim uniformly from the list or stop when it is empty, so
//       the list becomes [the Sim FarDesc.Pick draws over the full pool] or [] (a one-item list takes no draw in EA).
//   AllTownieSimDescriptions()  narrowed once while a flagged site runs (GetRandomNPC: one uniform draw over the
//       untouched townies; PossiblySpawnZombie: EA's 101-try draw with replacement, simulated over the joined list,
//       giving [the zombie] or [] when the tries run out; both outcomes of [] equal EA's give-up path).
//   Rewritten from the behaviour: ResortManager.TryHaveWedding, IndustrialOven.HireNewChef,
//       WishingWell.WishForLove.CreateRomanticInterest, Household.FindSuitableVirtualHome (the funds rank counts stored
//       households), RoleManagerTask.FillInWorldRole (RoleManagerTask.Simulate and FillRoles yield; this one does not).
using System;
using System.Collections.Generic;
using System.Reflection;
using Sims3.Gameplay;
using Sims3.Gameplay.ActiveCareer.ActiveCareers;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.ActorSystems;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Controllers;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Interactions;
using Sims3.Gameplay.Interfaces;
using Sims3.Gameplay.Objects.PerformanceObjects;
using Sims3.Gameplay.Roles;
using Sims3.Gameplay.Socializing;
using Sims3.Gameplay.Utilities;
using Sims3.SimIFace;
using Sims3.SimIFace.CAS;
using Sims3.Store.Objects;
using Sims3.UI.CAS;
using Sims3.UI.Controller;

namespace Atlas
{
    static class FarDescSitesTownie
    {
        const BindingFlags kAll = BindingFlags.Instance | BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;
        const uint kAgeSpecies = 0x7F | 0xCF00;  // CASAgeGenderFlags AgeMask | SpeciesMask [verified, decompiled enum]

        // Every reflected member a swapped body needs is bound here, before its swap; a missing one leaves that site (and
        // any site sharing its swap) unhooked, so Enable=1 stands down instead of a body throwing mid-site.
        internal static void Apply()
        {
            Type hh = typeof(Household);
            if (BindWhere())
            {
                FarDesc.Site("ShowStage.CreateAnNPCPerformer", hh, "AllTownieSimDescriptions", new Type[] { typeof(Predicate<SimDescription>) }, typeof(FdTownieHooks), "WhereHook", "WhereOrig");
                if (FarDesc.SiteHooked("ShowStage.CreateAnNPCPerformer")) FarDesc.Proven("RoommateManager.RoommateValidation");  // same swap
            }
            mBasicNpc = typeof(NPCShowManager).GetMethod("BasicNPCTest", kAll);
            mZombifiable = typeof(LunarCycleManager).GetMethod("IsZombifiable", kAll);
            if ((mBasicNpc != null || mZombifiable != null) && FarDesc.Swap(hh, "AllTownieSimDescriptions", Type.EmptyTypes, typeof(FdTownieHooks), "AllHook", "AllOrig"))
            {
                if (mBasicNpc != null) FarDesc.Site("NPCShowManager.GetRandomNPC", typeof(NPCShowManager), "GetRandomNPC",
                    new Type[] { typeof(Sim).MakeByRefType(), typeof(Lot).MakeByRefType(), typeof(bool), typeof(bool) }, typeof(FdTownieHooks), "ShowNpcHook", "ShowNpcOrig");
                if (mZombifiable != null) FarDesc.Site("LunarCycleManager.PossiblySpawnZombie", typeof(LunarCycleManager), "PossiblySpawnZombie", Type.EmptyTypes, typeof(FdTownieHooks), "ZombieHook", "ZombieOrig");
            }
            if (BindWedding()) FarDesc.Site("ResortManager.TryHaveWedding", typeof(ResortManager), "TryHaveWedding", Type.EmptyTypes, typeof(FdWeddingHook), "TryHook", "TryOrig");
            if (BindChef()) FarDesc.Site("IndustrialOven.HireNewChef", typeof(IndustrialOven), "HireNewChef", Type.EmptyTypes, typeof(FdChefHook), "HireHook", "HireOrig");
            fPerSlot = hh.GetField("kVirtualHomeAssignmentWeightPenaltyPerSlotFilled", kAll);
            fPerOrder = hh.GetField("kVirtualHomeAssignmentWeightPenaltyPerOrderOffofFamilyFundsOrder", kAll);
            if (fPerSlot != null && fPerOrder != null)
                FarDesc.Site("Household.FindSuitableVirtualHome", hh, "FindSuitableVirtualHome", new Type[] { typeof(List<Lot>), typeof(int), typeof(int) }, typeof(FdVirtualHomeHook), "HomeHook", "HomeOrig");
            Type wish = typeof(WishingWell).GetNestedType("WishForLove", BindingFlags.Public | BindingFlags.NonPublic);
            if (wish != null) FarDesc.Site("WishingWell.WishForLove.CreateRomanticInterest", wish, "CreateRomanticInterest", new Type[] { typeof(Sim) }, typeof(FdWishHook), "CreateHook", "CreateOrig");
            mCreateRole = typeof(Role).GetMethod("CreateRole", kAll, null, new Type[] { typeof(RoleData), typeof(SimDescription), typeof(IRoleGiver) }, null);
            if (mCreateRole != null)
                FarDesc.Site("RoleManagerTask.Simulate", typeof(RoleManagerTask), "FillInWorldRole",
                    new Type[] { typeof(Role.RoleType), typeof(IRoleGiver), typeof(List<SimDescription>), typeof(List<SimDescription>) }, typeof(FdRoleHook), "FillHook", "FillOrig");
            fParents = typeof(Genealogy).GetField("mNaturalParents", kAll);  // RootBits: null gives every root bit (superset)
            World.OnWorldQuitEventHandler += delegate { Reset(); };
        }

        static bool BindWhere()
        {
            MethodInfo p = typeof(ShowStage).GetMethod("ValidPerformer", kAll, null, new Type[] { typeof(SimDescription) }, null);
            MethodInfo r = typeof(RoommateManager).GetMethod("CanBeRoommate", kAll, null, new Type[] { typeof(SimDescription) }, null);
            if (p == null || r == null) return false;
            sPerformer = p.MethodHandle.Value; sRoommate = r.MethodHandle.Value;
            return true;
        }

        static bool BindWedding()
        {
            Type t = typeof(ResortManager);
            fOwnerLot = t.GetField("mOwnerLot", kAll); fPartySize = t.GetField("kNPCWeddingPartySize", kAll);
            mNotInUse = t.GetMethod("IsNotInUse", kAll); mCanWed = t.GetMethod("CanBeWedAtResort", kAll, null, new Type[] { typeof(SimDescription) }, null);
            mFormal = t.GetMethod("InstantiateWithFormalwear", kAll);
            Type h = t.GetNestedType("StartWeddingHelper", BindingFlags.Public | BindingFlags.NonPublic);
            cHelper = h != null ? h.GetConstructor(kAll, null, new Type[] { typeof(Sim), typeof(Sim), typeof(List<Sim>), typeof(Lot), typeof(IWeddingArch) }, null) : null;
            mSetAlarm = h != null ? h.GetMethod("SetWeddingAlarm", kAll) : null;
            return fOwnerLot != null && fPartySize != null && mNotInUse != null && mCanWed != null && mFormal != null && cHelper != null && mSetAlarm != null;
        }

        static bool BindChef()
        {
            Type t = typeof(IndustrialOven);
            fLastPaid = t.GetField("mLastPaid", kAll); fQuit = t.GetField("mDailyQuitChance", kAll);
            fPref = t.GetField("mPreferredChef", kAll); fFired = t.GetField("mRecentlyFired", kAll); mCanChef = t.GetMethod("CanBeActiveChef", kAll);
            return fLastPaid != null && fQuit != null && fPref != null && fFired != null && mCanChef != null;
        }

        // a swapped body threw: counted, one line per site, EA's body (or EA's give-up) answers the call
        static readonly Dictionary<string, bool> sFailed = new Dictionary<string, bool>();
        internal static void Fail(string site, Exception e)
        {
            FarDesc.Count("mhSiteError");
            if (sFailed.ContainsKey(site)) return;
            sFailed[site] = true;
            FarDesc.Say("atlas:fd ERROR step site " + site + ": " + e.GetType().Name + ": " + e.Message + " (EA's body answers)");
        }

        // ---- shared ----

        internal static int Site(string key) { return FarDesc.SiteIndex(key); }

        // a one-Sim list for a caller that draws one Sim uniformly, or none
        internal static List<SimDescription> One(SimDescription d)
        {
            FarDesc.Count("mhTowniePick");
            List<SimDescription> l = new List<SimDescription>();
            if (d != null) l.Add(d);
            return l;
        }

        internal static bool Related(SimDescription to, SimDescription d) { return d != to && to.Genealogy.IsBloodRelated(d.Genealogy); }

        static FieldInfo fParents;

        // root bits of a Sim's natural family tree (FarDescRulesTownie.RootBits): held in the facet at evict
        internal static uint RootBits(SimDescription d)
        {
            try
            {
                Genealogy g = d.Genealogy;
                if (g == null) return FarDescRulesTownie.kAllRoots;
                List<ulong> roots = new List<ulong>();
                List<Genealogy> todo = new List<Genealogy>(), seen = new List<Genealogy>();
                todo.Add(g);
                while (todo.Count > 0)
                {
                    Genealogy x = todo[todo.Count - 1]; todo.RemoveAt(todo.Count - 1);
                    if (seen.Contains(x)) continue;
                    seen.Add(x);
                    List<Genealogy> up = fParents.GetValue(x) as List<Genealogy>;
                    if (up != null && up.Count > 0) { todo.AddRange(up); continue; }
                    IMiniSimDescription m = x.IMiniSimDescription;
                    roots.Add(m != null ? m.SimDescriptionId : 0);  // a node without a Sim: unknown, every bit
                    if (seen.Count > 512) return FarDescRulesTownie.kAllRoots;
                }
                return FarDescRulesTownie.RootBits(roots);
            }
            catch (Exception) { return FarDescRulesTownie.kAllRoots; }
        }

        // ---- narrowed wrappers ----

        static IntPtr sPerformer, sRoommate;
        static MethodInfo mBasicNpc, mZombifiable;

        // Load failures: the list is [] only when every resident and every stored candidate was refused or could not
        // come back. CreateAnNPCPerformer then gives up (EA's own empty path). RoommateValidation has no give-up: on []
        // it makes a new Sim, as EA does with an empty pool; a lost stored candidate (mhPickFallback) can lead there.
        internal static List<SimDescription> Where(Predicate<SimDescription> pred, List<SimDescription> residents)
        {
            IntPtr m = pred.Method.MethodHandle.Value;
            if (m == sPerformer) return One(FarDesc.Pick(Site("ShowStage.CreateAnNPCPerformer"), residents, FarDescRulesTownie.Performer(), pred));
            RoommateManager rm = pred.Target as RoommateManager;
            int g = rm == null ? 0 : rm.RoommateType == RoommateManager.RoommateTypes.Male ? 1 : rm.RoommateType == RoommateManager.RoommateTypes.Female ? 2 : 0;
            return One(FarDesc.Pick(Site("RoommateManager.RoommateValidation"), residents, FarDescRulesTownie.Roommate(g), pred));
        }

        internal static bool Narrowed(Predicate<SimDescription> pred)
        {
            IntPtr m = pred.Method.MethodHandle.Value;
            return m == sPerformer || m == sRoommate;
        }

        // NPCShowManager.GetRandomNPC's townie fallback: one uniform draw over townies without a Sim object that pass
        // EA's basic NPC test
        internal static List<SimDescription> ShowNpc(List<SimDescription> residents)
        {
            Predicate<SimDescription> basic = (Predicate<SimDescription>)Delegate.CreateDelegate(typeof(Predicate<SimDescription>), mBasicNpc);
            return One(FarDesc.Pick(Site("NPCShowManager.GetRandomNPC"), residents, FarDescRulesTownie.TeenUpHuman(), delegate(SimDescription d) { return d.CreatedSim == null && basic(d); }));
        }

        sealed class ZombieSource : FarDescRulesTownie.IDrawSource
        {
            public List<SimDescription> Res; public List<ulong> Far; public Predicate<SimDescription> Ok;
            public Dictionary<int, SimDescription> Got = new Dictionary<int, SimDescription>();
            public int Rand(int n) { return RandomUtil.GetInt(0, n - 1); }
            public bool Accept(int k)
            {
                if (k < Res.Count) return Ok(Res[k]);
                SimDescription d;
                if (!Got.TryGetValue(k, out d))
                {
                    ulong id = Far[k - Res.Count];
                    FarDescCore.Facets f;
                    if (FarDesc.FacetOf(id, out f) && !FarDescRulesTownie.TeenUpHuman().Accepts(f)) { FarDesc.Count("mhTownieFacetSkip"); return false; }  // EA refuses it for certain
                    d = FarDesc.LoadFar(id);
                    Got[k] = d;
                }
                return d != null && Ok(d);
            }
        }

        // LunarCycleManager.PossiblySpawnZombie: EA's draw with replacement over every townie, stored ones included
        internal static List<SimDescription> Zombie(List<SimDescription> residents)
        {
            ZombieSource src = new ZombieSource();
            src.Res = residents; src.Far = FarDesc.FarSimIds();
            src.Ok = (Predicate<SimDescription>)Delegate.CreateDelegate(typeof(Predicate<SimDescription>), mZombifiable);
            int k = FarDescRulesTownie.DrawWithReplacement(residents.Count + src.Far.Count, src, FarDescRulesTownie.kZombieTries);
            if (k < 0) return One(null);
            return One(k < residents.Count ? residents[k] : src.Got[k]);
        }

        // ---- ResortManager.TryHaveWedding ----

        static FieldInfo fOwnerLot, fPartySize;
        static MethodInfo mNotInUse, mCanWed, mFormal, mSetAlarm;
        static ConstructorInfo cHelper;

        static Sim Formal(ResortManager rm, SimDescription d)
        {
            if (d.CreatedSim == null) return (Sim)mFormal.Invoke(rm, new object[] { d });
            d.CreatedSim.SwitchToOutfitWithoutSpin(OutfitCategories.Formalwear);
            return d.CreatedSim;
        }

        // the guest pool of EA's wedding: blood relatives (a multiset: a relative of both appears twice), drawn uniformly
        // without replacement; resident entries are known, stored ones are tested after they are loaded (FarDescCore.Pick)
        sealed class GuestSource : FarDescCore.IPickSource
        {
            public List<SimDescription> Known = new List<SimDescription>();
            public List<ulong> CandId = new List<ulong>(); public List<SimDescription> CandOf = new List<SimDescription>();
            public List<int> Rejected = new List<int>();
            public SimDescription Chosen; public int ChosenKnown = -1, ChosenCand = -1;
            public int Rand(int n) { return RandomUtil.GetInt(0, n - 1); }
            public bool AcceptResident(int i) { Chosen = Known[i]; ChosenKnown = i; return true; }
            public bool AcceptFar(ulong c)
            {
                int i = (int)c;
                SimDescription d = FarDesc.LoadFar(CandId[i]);
                if (d != null && Related(CandOf[i], d)) { Chosen = d; ChosenCand = i; return true; }
                Rejected.Add(i);
                return false;
            }
            public void AddFor(SimDescription to, List<ulong> far)
            {
                foreach (SimDescription d in Household.AllTownieSimDescriptions()) if (Related(to, d)) Known.Add(d);
                uint bits = RootBits(to);
                foreach (ulong id in far)
                {
                    FarDescCore.Facets f;
                    if (!FarDesc.FacetOf(id, out f)) continue;
                    if (FarDescRulesTownie.MayBeBloodRelated(bits, FarDescRulesTownie.Roots(f.HomeLot))) { CandId.Add(id); CandOf.Add(to); }
                    else FarDesc.Count("mhTownieFacetSkip");
                }
            }
            // one draw; null when the multiset is empty (every candidate left was not a relative)
            public SimDescription Draw(int site)
            {
                Chosen = null; ChosenKnown = ChosenCand = -1; Rejected.Clear();
                List<ulong> idx = new List<ulong>();
                for (int i = 0; i < CandId.Count; i++) idx.Add((ulong)i);
                FarDescCore.PickResult r = FarDescCore.Pick(Known.Count, idx, this, new int[Known.Count + idx.Count]);
                FarDesc.Count("mhPick"); FarDesc.Count("mhPickFar", r.FarLoads); FarDesc.Count("mhPickFarRejected", r.FarRejected);
                List<int> gone = new List<int>(Rejected);
                if (ChosenCand >= 0) gone.Add(ChosenCand);
                gone.Sort();
                for (int j = gone.Count - 1; j >= 0; j--) { CandId.RemoveAt(gone[j]); CandOf.RemoveAt(gone[j]); }
                if (ChosenKnown >= 0) Known.RemoveAt(ChosenKnown);
                return r.Found ? Chosen : null;
            }
        }

        internal sealed class Prep { public Lot Lot; public IResortTower[] Towers; public IWeddingArch Arch; public SimDescription A, B; public List<SimDescription> Guests; }

        // the wedding's draws (loads only, no other side effect); null = EA gives up (returns false)
        internal static Prep WeddingDraw(ResortManager rm)
        {
            Prep w = new Prep();
            Lot lot = w.Lot = (Lot)fOwnerLot.GetValue(rm);
            List<IWeddingArch> arches = lot.GetObjects<IWeddingArch>((Predicate<IWeddingArch>)Delegate.CreateDelegate(typeof(Predicate<IWeddingArch>), mNotInUse));
            if (arches.Count == 0) return null;
            w.Towers = lot.GetObjects<IResortTower>();
            if (w.Towers == null) return null;
            w.Arch = RandomUtil.GetRandomObjectFromList(arches);
            Predicate<SimDescription> canWed = (Predicate<SimDescription>)Delegate.CreateDelegate(typeof(Predicate<SimDescription>), mCanWed);
            int site = Site("ResortManager.TryHaveWedding");
            FarDesc.Count("mhTowniePick");
            SimDescription a = w.A = FarDesc.Pick(site, Household.AllTownieSimDescriptions(canWed), FarDescRulesTownie.Wedding(), canWed);
            if (a == null) return null;
            SimDescription b = a.Partner;
            if (b == null)
            {
                b = FarDesc.Pick(site, Household.AllTownieSimDescriptions(canWed), FarDescRulesTownie.Wedding(),
                    delegate(SimDescription d) { return d != a && canWed(d) && !Related(a, d); });
                if (b == null) return null;
            }
            w.B = b;
            GuestSource guests = new GuestSource();
            List<ulong> far = FarDesc.FarSimIds();
            guests.AddFor(a, far);
            guests.AddFor(b, far);
            // every draw first (loads only), the instantiations after: a fault in the draws leaves EA's body to answer
            List<SimDescription> chosen = new List<SimDescription>();
            int size = (int)fPartySize.GetValue(null);
            while (chosen.Count < size)
            {
                SimDescription g = guests.Draw(site);
                if (g == null)
                {
                    g = FarDesc.Pick(site, Household.AllTownieSimDescriptions(), FarDescRulesTownie.YoungAdultUp(), delegate(SimDescription d) {
                        return d.YoungAdultOrAbove && d != a && d != b && !chosen.Contains(d);
                    });
                }
                if (g == null) break;
                chosen.Add(g);
            }
            w.Guests = chosen;
            return w;
        }

        // the wedding's side effects (EA's order: couple and guests in formalwear, partner state, tower exits, alarm)
        internal static bool Wedding(ResortManager rm, Prep w)
        {
            Lot lot = w.Lot; IResortTower[] towers = w.Towers; IWeddingArch arch = w.Arch; SimDescription a = w.A, b = w.B;
            Sim sa = Formal(rm, a), sb = Formal(rm, b);
            List<Sim> party = new List<Sim>();
            foreach (SimDescription g in w.Guests) party.Add(Formal(rm, g));
            Relationship rel = a.GetRelationship(b, true);
            if (a.Partner != b)
            {
                rel.ForceChangeState(LongTermRelationshipTypes.Partner);
                rel.ProposerDesc = RandomUtil.CoinFlip() ? a : b;
            }
            IResortTower tower = RandomUtil.GetRandomObjectFromList(towers);
            InteractionDefinition exit = tower.GetExitTowerSkipWaitDefinition();
            sa.InteractionQueue.CancelAllInteractions();
            sb.InteractionQueue.CancelAllInteractions();
            object helper = cHelper.Invoke(new object[] { sa, sb, party, lot, arch });
            sa.InteractionQueue.Add(exit.CreateInstance(tower, sa, new InteractionPriority(InteractionPriorityLevel.CriticalNPCBehavior), false, false));
            sb.InteractionQueue.Add(exit.CreateInstance(tower, sb, new InteractionPriority(InteractionPriorityLevel.CriticalNPCBehavior), false, false));
            foreach (Sim s in party)
            {
                s.InteractionQueue.CancelAllInteractions();
                tower = RandomUtil.GetRandomObjectFromList(towers);
                exit = tower.GetExitTowerSkipWaitDefinition();
                s.InteractionQueue.Add(exit.CreateInstance(tower, s, new InteractionPriority(InteractionPriorityLevel.CriticalNPCBehavior), false, false));
            }
            mSetAlarm.Invoke(helper, null);
            return true;
        }

        // ---- new Sims placed in a townie household: IndustrialOven.HireNewChef, WishForLove.CreateRomanticInterest ----

        // EA: a uniform draw over the townie households, the new Sim joins it; else the NPC household
        static void PlaceInTownie(string site, SimDescription d)
        {
            Household h;
            try { h = FarDesc.PickHousehold(site, Household.GetTownieHouseholds(), delegate(Household x) { return true; }); }
            catch (Exception e)
            {
                Fail(site, e);
                List<Household> res = Household.GetTownieHouseholds();  // EA's draw over the resident townie households
                h = res.Count > 0 ? RandomUtil.GetRandomObjectFromList(res) : null;
            }
            if (h != null) h.Add(d);
            if (d.Household == null) Household.NpcHousehold.Add(d);
        }

        static FieldInfo fLastPaid, fQuit, fPref, fFired;
        static MethodInfo mCanChef;

        internal static SimDescription Chef(IndustrialOven oven)
        {
            object paid0 = fLastPaid.GetValue(oven), quit0 = fQuit.GetValue(oven);
            string site = "IndustrialOven.HireNewChef";
            try
            {
            fLastPaid.SetValue(oven, DateAndTime.Invalid);
            fQuit.SetValue(oven, 0f);
            List<ulong> taken = new List<ulong>();
            foreach (IndustrialOven o in Sims3.Gameplay.Queries.GetObjects<IndustrialOven>())
            {
                if (o == null) continue;
                ulong p = (ulong)fPref.GetValue(o);
                if (p != 0) taken.Add(p);
            }
            ulong fired = (ulong)fFired.GetValue(oven);
            Predicate<SimDescription> can = (Predicate<SimDescription>)Delegate.CreateDelegate(typeof(Predicate<SimDescription>), oven, mCanChef);
            FarDesc.Count("mhTowniePick");
            SimDescription d = FarDesc.Pick(Site(site), Household.AllTownieSimDescriptions(), FarDescRulesTownie.Chef(),
                delegate(SimDescription x) { return can(x) && x.SimDescriptionId != fired && !taken.Contains(x.SimDescriptionId); });
            // EA creates a chef when no townie qualifies and has no give-up (both callers use the answer), so a lost
            // stored candidate (mhPickFallback) can lead to a new chef here too
            if (d == null)
            {
                CASAgeGenderFlags age = RandomUtil.CoinFlip() ? CASAgeGenderFlags.YoungAdult : CASAgeGenderFlags.Adult;
                CASAgeGenderFlags gender = RandomUtil.CoinFlip() ? CASAgeGenderFlags.Male : CASAgeGenderFlags.Female;
                d = Genetics.MakeSim(age, gender, GameUtils.GetCurrentWorld(), uint.MaxValue);
                Genetics.AssignRandomTraits(d);
                WorldName w = GameUtils.GetCurrentWorld();
                d.FirstName = SimUtils.GetRandomGivenName(d.IsMale, w);
                d.LastName = SimUtils.GetRandomFamilyName(w);
                PlaceInTownie(site, d);
            }
            fPref.SetValue(oven, d.SimDescriptionId);
            return d;
            }
            catch (Exception e) { fLastPaid.SetValue(oven, paid0); fQuit.SetValue(oven, quit0); Fail(site, e); return null; }  // null: EA's body answers
        }

        internal static SimDescription RomanticInterest(Sim actor)
        {
            CASAgeGenderFlags age = RandomUtil.GetRandomObjectFromList(new CASAgeGenderFlags[] { CASAgeGenderFlags.Elder, CASAgeGenderFlags.Adult, CASAgeGenderFlags.YoungAdult });
            if (actor.SimDescription.Age == CASAgeGenderFlags.Teen) age = CASAgeGenderFlags.Teen;
            CASAgeGenderFlags gender = RandomUtil.CoinFlip() ? CASAgeGenderFlags.Female : CASAgeGenderFlags.Male;
            if (!actor.SimDescription.NotOpposedToRomanceWithGender(gender)) gender = gender == CASAgeGenderFlags.Female ? CASAgeGenderFlags.Male : CASAgeGenderFlags.Female;
            SimDescription d = Genetics.MakeSim(age, gender, GameUtils.GetCurrentWorld(), uint.MaxValue);
            if (d == null) return null;
            Genetics.AssignRandomTraits(d);
            FarDesc.Count("mhTowniePick");
            PlaceInTownie("WishingWell.WishForLove.CreateRomanticInterest", d);
            WorldName w = GameUtils.GetCurrentWorld();
            d.FirstName = SimUtils.GetRandomGivenName(d.IsMale, w);
            d.LastName = SimUtils.GetRandomFamilyName(w);
            return d;
        }

        // ---- Household.FindSuitableVirtualHome (no lot list given): the household's rank by family funds among every
        // townie household, stored ones by the funds held in their facet rows ----

        sealed class Slot { public Household H; public int Funds; }
        static FieldInfo fPerSlot, fPerOrder;

        // false: a fault before the move, EA's body answers. Note: List.Sort is unstable, so households with tied funds may
        // rank in another order than in EA's sort of the resident list alone (harmless: either order is one EA could give).
        internal static bool VirtualHome(Household me)
        {
            List<Lot> lots; int k;
            try
            {
            lots = LotManager.AllHabitableShellLots;
            if (lots.Count == 0) return true;
            List<Household> towns = Household.GetTownieHouseholds();
            if (!towns.Contains(me)) return true;
            List<Slot> slots = new List<Slot>();
            foreach (Household h in towns) { Slot s = new Slot(); s.H = h; s.Funds = h.FamilyFunds; slots.Add(s); }
            Dictionary<uint, bool> seen = new Dictionary<uint, bool>();
            foreach (ulong id in FarDesc.FarSimIds())
            {
                FarDescCore.Facets f;
                if (!FarDesc.FacetOf(id, out f) || seen.ContainsKey(f.HouseholdKey)) continue;
                seen[f.HouseholdKey] = true;
                Slot s = new Slot(); s.Funds = FarDescRulesTownie.Funds(f.HomeLot); slots.Add(s);
            }
            slots.Sort(delegate(Slot x, Slot y) { return x.Funds - y.Funds; });  // EA's comparison: funds difference
            int rank = 0;
            while (slots[rank].H != me) rank++;
            int min, max;
            FarDescRulesTownie.OptimalWindow(rank, slots.Count, lots.Count, out min, out max);
            int[] filled = new int[lots.Count];
            for (int i = 0; i < filled.Length; i++) filled[i] = lots[i].VirtualSlotsFilled;
            float[] w = FarDescRulesTownie.VirtualWeights(filled, min, max, (float)fPerSlot.GetValue(null), (float)fPerOrder.GetValue(null));
            FarDesc.Count("mhTowniePick");
            k = RandomUtil.GetWeightedIndex(w);
            }
            catch (Exception e) { Fail("Household.FindSuitableVirtualHome", e); return false; }
            if (k < lots.Count) { lots[k].VirtualMoveIn(me); lots[k].PlaceInNPCDoor(me); }
            return true;
        }

        // ---- RoleManagerTask.FillInWorldRole: EA scans the townie list from a random start and takes the first good
        // Sim; the list is shared by every call of one Simulate pass and loses the Sims EA drops. The stored part of the
        // list (stored Sims at the pass's first call, in store order) is kept beside it for that pass. Odds: EA's scan
        // over the townie list with the stored part appended. The scan is order-sensitive (a Sim is taken from the starts
        // in the gap before it), so this is approximate: once groups move, the vanilla list order is not defined (loaded
        // groups are appended to the household list), and appending is the order EA itself walks after a load. ----

        internal sealed class Entry { public ulong Id; public SimDescription D; }
        static WeakReference sPassList;
        static readonly List<Entry> sPart = new List<Entry>();
        static MethodInfo mCreateRole;

        // world quit and FarDesc.IndexReset (a reload without a quit): the pass state holds descriptions
        internal static void Reset() { sPassList = null; sPart.Clear(); sFailed.Clear(); }

        internal static List<Entry> StoredPart(List<SimDescription> townies)
        {
            if (sPassList != null && sPassList.Target == townies) return sPart;
            sPassList = new WeakReference(townies);
            sPart.Clear();
            if (!FarDesc.FarActive) return sPart;
            Dictionary<ulong, bool> listed = new Dictionary<ulong, bool>();
            foreach (SimDescription d in townies) if (d != null) listed[d.SimDescriptionId] = true;
            foreach (ulong id in FarDesc.FarSimIds()) if (!listed.ContainsKey(id)) { Entry e = new Entry(); e.Id = id; sPart.Add(e); }
            return sPart;
        }

        sealed class RoleScan : FarDescRulesTownie.IScanSource
        {
            public List<SimDescription> List; public List<Entry> Part; public RoleData Data; public IRoleGiver Giver;
            public int Classify(int idx)
            {
                SimDescription d;
                if (idx < List.Count)
                {
                    d = List[idx];
                    FarDescCore.Facets g;
                    // the pass's lists live across EA's sleeps: a Sim stored since the pass began is loaded back
                    // when the scan reaches it (its old object was disposed), never handed to CreateRole
                    if (d != null && FarDesc.FacetOf(d.SimDescriptionId, out g))
                    {
                        d = FarDesc.LoadFar(d.SimDescriptionId);
                        if (d == null) return FarDescRulesTownie.kScanSkip;
                        List[idx] = d;
                    }
                    if (d == null) return FarDescRulesTownie.kScanDrop;
                }
                else
                {
                    Entry e = Part[idx - List.Count];
                    if (e.D == null)
                    {
                        FarDescCore.Facets f;
                        if (FarDesc.FacetOf(e.Id, out f))
                        {
                            // decided from the row without a load: EA drops a Sim not valid for any role, skips one whose
                            // age and species the role does not take
                            if ((f.Flags & FarDescRulesTownie.kFRoleValid) == 0) { FarDesc.Count("mhTownieFacetSkip"); return FarDescRulesTownie.kScanDrop; }
                            CASAGSAvailabilityFlags ags = CASUtils.CASAGSAvailabilityFlagsFromCASAgeGenderFlags((CASAgeGenderFlags)(f.AgeGenderSpecies & kAgeSpecies));
                            if ((ags & Data.AvailableAgeSpecies) == 0) { FarDesc.Count("mhTownieFacetSkip"); return FarDescRulesTownie.kScanSkip; }
                        }
                        e.D = FarDesc.LoadFar(e.Id);
                        if (e.D == null) return FarDescRulesTownie.kScanSkip;  // could not come back now (mhPickFallback)
                    }
                    d = e.D;
                }
                if (d.AssignedRole != null || !Role.IsSimValidForAnyRole(d)) return FarDescRulesTownie.kScanDrop;
                return Role.IsSimGoodForRole(d, Data, Giver) ? FarDescRulesTownie.kScanTake : FarDescRulesTownie.kScanSkip;
            }
        }

        internal static bool sMutated;  // FillRole changed EA state (pref list, a role, the pass lists): a fault then gives up

        static void Drop(List<Entry> part, SimDescription d) { for (int i = part.Count - 1; i >= 0; i--) if (part[i].D == d || part[i].Id == d.SimDescriptionId) part.RemoveAt(i); }

        static Role CreateRole(RoleData data, SimDescription d, IRoleGiver giver)
        {
            return (Role)mCreateRole.Invoke(null, new object[] { data, d, giver });
        }

        // EA's body except the servobot branch (the hook calls EA's own for that)
        internal static Role FillRole(Role.RoleType role, RoleData data, IRoleGiver giver, List<SimDescription> residents, List<SimDescription> townies, List<Entry> part)
        {
            FarDesc.Count("mhTowniePick");
            Role made = null;
            List<ulong> pref;
            if (RoleManager.sPreferredSimsForRoles.TryGetValue(role, out pref) && pref.Count > 0)
            {
                ulong id = RandomUtil.GetRandomObjectFromList(pref);
                SimDescription d = SimDescription.Find(id);
                if (d == null) { sMutated = true; pref.Remove(id); }
                else if (d.AssignedRole == null && Role.IsSimValidForAnyRole(d) && Role.IsSimGoodForRole(d, data, giver))
                {
                    sMutated = true;
                    made = CreateRole(data, d, giver);
                    residents.Remove(d); townies.Remove(d); Drop(part, d);
                }
            }
            if (made != null) return made;
            bool fromResidents = data.FillRoleFrom == Role.RoleFillFrom.Residents;
            RoleScan scan = new RoleScan();
            scan.List = fromResidents ? residents : townies; scan.Part = fromResidents ? new List<Entry>() : part; scan.Data = data; scan.Giver = giver;
            int n = scan.List.Count + scan.Part.Count;
            int start = RandomUtil.GetInt(n - 1);
            List<int> drop = new List<int>();
            int took = FarDescRulesTownie.Scan(n, start, scan, drop);
            sMutated = true;  // the scan may have replaced reloaded entries in the pass list
            if (took >= 0)
            {
                SimDescription d = took < scan.List.Count ? scan.List[took] : scan.Part[took - scan.List.Count].D;
                made = CreateRole(data, d, giver);
            }
            List<SimDescription> gone = new List<SimDescription>();
            List<Entry> goneE = new List<Entry>();
            foreach (int i in drop) { if (i < scan.List.Count) gone.Add(scan.List[i]); else goneE.Add(scan.Part[i - scan.List.Count]); }
            foreach (SimDescription d in gone) scan.List.Remove(d);
            foreach (Entry e in goneE) scan.Part.Remove(e);
            return made;
        }
    }

    // ---- swapped bodies ----

    public static class FdTownieHooks
    {
        static int sMode;  // narrows the next AllTownieSimDescriptions() call once: 1 show NPC fallback, 2 zombie

        public static List<SimDescription> WhereHook(Predicate<SimDescription> pred)
        {
            if (!FarDesc.FarActive || pred == null || !FarDescSitesTownie.Narrowed(pred)) return WhereOrig(pred);
            try { return FarDescSitesTownie.Where(pred, WhereOrig(pred)); }
            catch (Exception e) { FarDescSitesTownie.Fail("AllTownieSimDescriptions(predicate)", e); return WhereOrig(pred); }
        }
        public static List<SimDescription> WhereOrig(Predicate<SimDescription> pred) { return null; }

        public static List<SimDescription> AllHook()
        {
            int mode = sMode; sMode = 0;
            if (mode == 0 || !FarDesc.FarActive) return AllOrig();
            try { return mode == 1 ? FarDescSitesTownie.ShowNpc(AllOrig()) : FarDescSitesTownie.Zombie(AllOrig()); }
            catch (Exception e) { FarDescSitesTownie.Fail(mode == 1 ? "NPCShowManager.GetRandomNPC" : "LunarCycleManager.PossiblySpawnZombie", e); return AllOrig(); }
        }
        public static List<SimDescription> AllOrig() { return null; }

        // EA's body runs; its one townie list is narrowed (nothing before it in the body asks for townies [verified])
        public static void ShowNpcHook(ref Sim npc, ref Lot lot, bool tips, bool careerLow)
        {
            if (!FarDesc.FarActive) { ShowNpcOrig(ref npc, ref lot, tips, careerLow); return; }
            sMode = 1;
            try { ShowNpcOrig(ref npc, ref lot, tips, careerLow); } finally { sMode = 0; }
        }
        public static void ShowNpcOrig(ref Sim npc, ref Lot lot, bool tips, bool careerLow) { }

        public static void ZombieHook()
        {
            if (!FarDesc.FarActive) { ZombieOrig(); return; }
            sMode = 2;
            try { ZombieOrig(); } finally { sMode = 0; }
        }
        public static void ZombieOrig() { }
    }

    public class FdWeddingHook
    {
        public bool TryHook()
        {
            if (!FarDesc.FarActive) return TryOrig();
            ResortManager rm = (ResortManager)(object)this;
            FarDescSitesTownie.Prep w;
            try { w = FarDescSitesTownie.WeddingDraw(rm); }
            catch (Exception e) { FarDescSitesTownie.Fail("ResortManager.TryHaveWedding", e); return TryOrig(); }  // draws only so far
            if (w == null) return false;
            try { return FarDescSitesTownie.Wedding(rm, w); }
            catch (Exception e) { FarDescSitesTownie.Fail("ResortManager.TryHaveWedding", e); return false; }  // EA's give-up value
        }
        public bool TryOrig() { return false; }
    }

    public class FdChefHook
    {
        public SimDescription HireHook() { if (!FarDesc.FarActive) return HireOrig(); return FarDescSitesTownie.Chef((IndustrialOven)(object)this) ?? HireOrig(); }
        public SimDescription HireOrig() { return null; }
    }

    public class FdWishHook
    {
        public SimDescription CreateHook(Sim actor) { if (!FarDesc.FarActive) return CreateOrig(actor); return FarDescSitesTownie.RomanticInterest(actor); }
        public SimDescription CreateOrig(Sim actor) { return null; }
    }

    public class FdVirtualHomeHook
    {
        public void HomeHook(List<Lot> lots, int min, int max)
        {
            if (!FarDesc.FarActive || lots != null) { HomeOrig(lots, min, max); return; }  // a given lot list: no townie rank
            if (!FarDescSitesTownie.VirtualHome((Household)(object)this)) HomeOrig(lots, min, max);
        }
        public void HomeOrig(List<Lot> lots, int min, int max) { }
    }

    public class FdRoleHook
    {
        public Role FillHook(Role.RoleType role, IRoleGiver giver, List<SimDescription> residents, List<SimDescription> townies)
        {
            // no stored part in this pass (nothing stored when it began): EA's body
            if (FarDescSitesTownie.StoredPart(townies).Count == 0) return FillOrig(role, giver, residents, townies);
            RoleData data = RoleData.GetDataForCurrentWorld(role, true);
            if (GameUtils.IsFutureWorld() && data.UseServobot) return FillOrig(role, giver, residents, townies);  // servobots only
            // no FarActive guard on purpose: a pass that began with stored Sims keeps scanning its loaded part
            FarDescSitesTownie.sMutated = false;
            try { return FarDescSitesTownie.FillRole(role, data, giver, residents, townies, FarDescSitesTownie.StoredPart(townies)); }
            catch (Exception e)
            {
                FarDescSitesTownie.Fail("RoleManagerTask.Simulate", e);
                return FarDescSitesTownie.sMutated ? null : FillOrig(role, giver, residents, townies);  // null: EA's give-up (FillRoles stops)
            }
        }
        public Role FillOrig(Role.RoleType role, IRoleGiver giver, List<SimDescription> residents, List<SimDescription> townies) { return null; }
    }
}
