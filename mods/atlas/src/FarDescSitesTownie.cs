// Class (b) pick sites of the far description store, townie-pool group (docs/045 §8.2). See FarDescSites.cs for the
// rules. A stored Sim's household has no home lot and is not special (pin rules), so every stored Sim is a townie and
// every stored household a townie household: each pool here is EA's resident townie pool plus the stored Sims (or
// households) a superset facet filter lets through (FarDescRulesTownie). Resident order first, stored in store order.
// Every swap takes EA's own body while nothing is stored. No swapped body yields [inferred: the bodies and what they
// call (Instantiate, AcquireOccupation, PromoteSim, interaction queues, Role.CreateRole, VirtualMoveIn) hold no sleep].
// No site here restates an EA body: each runs EA's own method and only narrows the townie lists it reads, or (role
// scan) runs EA's preferred-Sim try and then a scan written from a spec of what EA picks. Each site's spec is above it.
//
//   AllTownieSimDescriptions(predicate)  narrowed for two predicates (ShowStage.ValidPerformer,
//       RoommateManager.CanBeRoommate): both callers draw one Sim uniformly from the list or stop when it is empty, so
//       the list becomes [the Sim FarDesc.Pick draws over the full pool] or [] (a one-item list takes no draw in EA);
//       and for the wedding's three predicates while TryHaveWedding runs (WeddingRead).
//   AllTownieSimDescriptions()  narrowed once while a flagged site runs (GetRandomNPC: one uniform draw over the
//       untouched townies; PossiblySpawnZombie: up to 101 uniform draws with replacement over the joined list, the first
//       zombifiable one, giving [the zombie] or [] when the tries run out, both as EA's outcomes; HireNewChef: the chef).
//   GetTownieHouseholds()  narrowed once while HireNewChef or CreateRomanticInterest runs: [the household drawn over
//       resident and stored townie households] or [].
//   Household.FindSuitableVirtualHome  EA's explicit-list overload with the window ranked over resident and stored
//       households.
//   RoleManagerTask.FillInWorldRole  EA's preferred-Sim try, then the spec scan over the joined list (Simulate and
//       FillRoles yield; this one does not).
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
            // the wedding reads are narrowed inside the predicate swap above
            if (FarDesc.SiteHooked("ShowStage.CreateAnNPCPerformer") && BindWedding())
                FarDesc.Site("ResortManager.TryHaveWedding", typeof(ResortManager), "TryHaveWedding", Type.EmptyTypes, typeof(FdWeddingHook), "TryHook", "TryOrig");
            mBasicNpc = typeof(NPCShowManager).GetMethod("BasicNPCTest", kAll);
            mZombifiable = typeof(LunarCycleManager).GetMethod("IsZombifiable", kAll);
            bool all = FarDesc.Swap(hh, "AllTownieSimDescriptions", Type.EmptyTypes, typeof(FdTownieHooks), "AllHook", "AllOrig");
            bool town = FarDesc.Swap(hh, "GetTownieHouseholds", Type.EmptyTypes, typeof(FdTownieHooks), "TownHook", "TownOrig");
            if (all && mBasicNpc != null) FarDesc.Site("NPCShowManager.GetRandomNPC", typeof(NPCShowManager), "GetRandomNPC",
                new Type[] { typeof(Sim).MakeByRefType(), typeof(Lot).MakeByRefType(), typeof(bool), typeof(bool) }, typeof(FdTownieHooks), "ShowNpcHook", "ShowNpcOrig");
            if (all && mZombifiable != null) FarDesc.Site("LunarCycleManager.PossiblySpawnZombie", typeof(LunarCycleManager), "PossiblySpawnZombie", Type.EmptyTypes, typeof(FdTownieHooks), "ZombieHook", "ZombieOrig");
            if (all && town && BindChef()) FarDesc.Site("IndustrialOven.HireNewChef", typeof(IndustrialOven), "HireNewChef", Type.EmptyTypes, typeof(FdChefHook), "HireHook", "HireOrig");
            FarDesc.Site("Household.FindSuitableVirtualHome", hh, "FindSuitableVirtualHome", new Type[] { typeof(List<Lot>), typeof(int), typeof(int) }, typeof(FdVirtualHomeHook), "HomeHook", "HomeOrig");
            Type wish = typeof(WishingWell).GetNestedType("WishForLove", BindingFlags.Public | BindingFlags.NonPublic);
            if (town && wish != null) FarDesc.Site("WishingWell.WishForLove.CreateRomanticInterest", wish, "CreateRomanticInterest", new Type[] { typeof(Sim) }, typeof(FdWishHook), "CreateHook", "CreateOrig");
            MethodInfo createRole = typeof(Role).GetMethod("CreateRole", kAll, null, new Type[] { typeof(RoleData), typeof(SimDescription), typeof(IRoleGiver) }, null); // swap-safe: bound as CreateRoleFn, never invoked
            mCreateRole = createRole == null ? null : (CreateRoleFn)Delegate.CreateDelegate(typeof(CreateRoleFn), createRole);
            fRoleSim = typeof(Role).GetField("mSim", kAll);
            if (mCreateRole != null && fRoleSim != null)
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

        // ---- ResortManager.TryHaveWedding: EA's body runs; the townie lists it asks for are narrowed ----
        //
        // Spec of the picks (what EA's wedding chooses, with which odds): the first of the couple is uniform over the
        // townies who can be wed at the resort; the second is the first's partner, else uniform over the rest of that
        // pool minus the first's blood relatives (none left: no wedding). Guests fill the party: uniform draws without
        // replacement from the blood-relative multiset of both (a relative of both counts twice), then, once that is
        // empty, uniform draws over the young-adult-or-older townies not in the couple or party (none left: the party
        // stays short). We draw these over the full pool (FarDesc.Pick: stored Sims load only when drawn) at EA's first
        // townie read, then each of EA's reads returns its drawn part:
        //   1st CanBeWedAtResort read   [first] (one item: EA takes it without a draw); [] gives EA's no-wedding path
        //   1st IsBloodRelated read     the drawn relative guests; the second of the couple (no partner case) is added
        //                               to the list of the 1st read here, after EA removed the first and its relatives
        //                               from it, so EA's draw for the second sees [second] or []
        //   2nd IsBloodRelated read     []
        //   each IsYoungAdultOrOlder read  [the next drawn fallback guest] or [] (EA stops)
        // EA draws the relative guests from the handed list in a random order: a uniform shuffle of a uniform sample
        // without replacement is a uniform ordered sample, so the guest order keeps EA's odds.

        internal sealed class Wed
        {
            public int Step; public bool Off;
            public List<SimDescription> First; public SimDescription A, B;
            public List<SimDescription> Rel = new List<SimDescription>(), Fall = new List<SimDescription>();
            public int FallAt;
        }

        static IntPtr sCanWed, sRelated, sYoung;
        static FieldInfo fPartySize;

        static bool BindWedding()
        {
            Type t = typeof(ResortManager);
            fPartySize = t.GetField("kNPCWeddingPartySize", kAll);
            MethodInfo cw = t.GetMethod("CanBeWedAtResort", kAll, null, new Type[] { typeof(SimDescription) }, null);
            MethodInfo ya = t.GetMethod("IsYoungAdultOrOlder", kAll, null, new Type[] { typeof(SimDescription) }, null);
            Type h = t.GetNestedType("IsBloodRelationHelper", BindingFlags.Public | BindingFlags.NonPublic);
            MethodInfo br = h != null ? h.GetMethod("IsBloodRelated", kAll, null, new Type[] { typeof(SimDescription) }, null) : null;
            if (fPartySize == null || cw == null || ya == null || br == null) return false;
            sCanWed = cw.MethodHandle.Value; sYoung = ya.MethodHandle.Value; sRelated = br.MethodHandle.Value;
            return true;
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
            public SimDescription Draw()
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

        // every pick of the spec above (loads only, no other side effect), at EA's first townie read
        static void WeddingDraw(Wed w, Predicate<SimDescription> canWed, List<SimDescription> pool)
        {
            int site = Site("ResortManager.TryHaveWedding");
            SimDescription a = FarDesc.Pick(site, pool, FarDescRulesTownie.Wedding(), canWed);
            w.A = a;
            if (a == null) return;
            SimDescription b = a.Partner;
            if (b == null)
                b = FarDesc.Pick(site, FdTownieHooks.WhereOrig(canWed), FarDescRulesTownie.Wedding(),
                    delegate(SimDescription d) { return d != a && canWed(d) && !Related(a, d); });
            w.B = b;
            if (b == null) return;
            GuestSource guests = new GuestSource();
            List<ulong> far = FarDesc.FarSimIds();
            guests.AddFor(a, far);
            guests.AddFor(b, far);
            Predicate<SimDescription> young = (Predicate<SimDescription>)Delegate.CreateDelegate(typeof(Predicate<SimDescription>),
                typeof(ResortManager).GetMethod("IsYoungAdultOrOlder", kAll, null, new Type[] { typeof(SimDescription) }, null));
            List<SimDescription> party = new List<SimDescription>();
            int size = (int)fPartySize.GetValue(null);
            while (party.Count < size)
            {
                SimDescription g = w.Fall.Count == 0 ? guests.Draw() : null;
                if (g != null) { w.Rel.Add(g); party.Add(g); continue; }
                g = FarDesc.Pick(site, Household.AllTownieSimDescriptions(), FarDescRulesTownie.YoungAdultUp(),
                    delegate(SimDescription d) { return young(d) && d != a && d != b && !party.Contains(d); });
                if (g == null) break;
                w.Fall.Add(g); party.Add(g);
            }
        }

        // one of EA's townie reads inside TryHaveWedding; null: not a wedding read, the caller goes on as usual
        internal static List<SimDescription> WeddingRead(Wed w, Predicate<SimDescription> pred)
        {
            IntPtr m = pred.Method.MethodHandle.Value;
            int read = m == sCanWed ? FarDescRulesTownie.kReadCanWed : m == sRelated ? FarDescRulesTownie.kReadRelated
                : m == sYoung ? FarDescRulesTownie.kReadYoung : FarDescRulesTownie.kReadOther;
            int act = FarDescRulesTownie.WeddingStep(ref w.Step, read);
            if (act == FarDescRulesTownie.kWedDraw)
            {
                List<SimDescription> pool = FdTownieHooks.WhereOrig(pred);
                try { WeddingDraw(w, pred, pool); }
                catch (Exception e) { w.Off = true; Fail("ResortManager.TryHaveWedding", e); return pool; }  // EA's body over the residents
                w.First = One(w.A);
                return w.First;
            }
            if (act == FarDescRulesTownie.kWedRelatives)
            {
                if (w.A != null && w.A.Partner == null && w.B != null) w.First.Add(w.B);
                return new List<SimDescription>(w.Rel);
            }
            if (act == FarDescRulesTownie.kWedEmpty) return new List<SimDescription>();
            if (act == FarDescRulesTownie.kWedFallback)
            {
                List<SimDescription> l = new List<SimDescription>();
                if (w.FallAt < w.Fall.Count) l.Add(w.Fall[w.FallAt++]);
                return l;
            }
            return null;
        }

        // ---- IndustrialOven.HireNewChef, WishingWell.WishForLove.CreateRomanticInterest: EA's bodies run ----
        //
        // Spec: the chef is uniform over the townies EA's chef test takes (not fired here, not preferred at another
        // oven); with none, EA makes a new Sim. A new Sim (chef or romantic interest) joins a townie household drawn
        // uniformly, else the NPC household. The chef is drawn over the full pool before EA's body and EA's one townie
        // read returns [chef] or []; EA's one townie-household read returns [the household FarDesc.PickHousehold draws]
        // or [] (one item: EA takes it without a draw). EA's tests then pass the handed Sim unchanged.

        static FieldInfo fPref, fFired;
        static MethodInfo mCanChef;

        static bool BindChef()
        {
            Type t = typeof(IndustrialOven);
            fPref = t.GetField("mPreferredChef", kAll); fFired = t.GetField("mRecentlyFired", kAll); mCanChef = t.GetMethod("CanBeActiveChef", kAll);
            return fPref != null && fFired != null && mCanChef != null;
        }

        internal static SimDescription ChefDraw(IndustrialOven oven)
        {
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
            // EA has no give-up here (both callers use the answer): a lost stored candidate (mhPickFallback) can lead to
            // a new chef, as an empty pool does in EA
            return FarDesc.Pick(Site("IndustrialOven.HireNewChef"), Household.AllTownieSimDescriptions(), FarDescRulesTownie.Chef(),
                delegate(SimDescription x) { return can(x) && x.SimDescriptionId != fired && !taken.Contains(x.SimDescriptionId); });
        }

        internal static List<Household> OneHousehold(string site, List<Household> residents)
        {
            FarDesc.Count("mhTowniePick");
            Household h = FarDesc.PickHousehold(site, residents, delegate(Household x) { return true; });
            List<Household> l = new List<Household>();
            if (h != null) l.Add(h);
            return l;
        }

        // ---- Household.FindSuitableVirtualHome (no lot list given): EA's body runs with an explicit lot list ----
        //
        // Spec of EA's no-list call: over the habitable shell lots (none: nothing), for a townie household only, a window
        // of lot indices around the household's rank by family funds among the townie households (OptimalWindow), then
        // EA's weighted lot draw for that window, the move-in, and the NPC door. We rank among the resident and the
        // stored townie households (funds held in the facet rows) and call EA's own explicit-list overload with the
        // window; that overload skips only the NPC door, which we then ask of the lot EA moved the household into.

        sealed class Slot { public Household H; public int Funds; }

        // false: EA's body answers (nothing to do, or a fault before the call)
        internal static bool VirtualWindow(Household me, out List<Lot> lots, out int min, out int max)
        {
            lots = null; min = max = 0;
            try
            {
                lots = LotManager.AllHabitableShellLots;
                if (lots.Count == 0) return false;
                List<Household> towns = Household.GetTownieHouseholds();
                if (!towns.Contains(me)) return false;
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
                if (seen.Count == 0) return false;  // nothing stored counts: EA's own rank
                // ascending funds; List.Sort is unstable, so tied funds may rank in another order than EA's sort of the
                // resident list alone (either order is one EA could give)
                slots.Sort(delegate(Slot x, Slot y) { return x.Funds - y.Funds; });
                int rank = 0;
                while (slots[rank].H != me) rank++;
                FarDescRulesTownie.OptimalWindow(rank, slots.Count, lots.Count, out min, out max);
                FarDesc.Count("mhTowniePick");
                return true;
            }
            catch (Exception e) { Fail("Household.FindSuitableVirtualHome", e); return false; }
        }

        // the lot whose virtual slots grew by EA's move-in (null: none did)
        internal static Lot MovedInto(List<Lot> lots, int[] before)
        {
            for (int i = 0; i < lots.Count; i++) if (lots[i].VirtualSlotsFilled > before[i]) return lots[i];
            return null;
        }

        // ---- RoleManagerTask.FillInWorldRole ----
        //
        // Spec of EA's scan (after the preferred-Sim try, which EA's own body runs, see FdRoleHook): over the pass's
        // townie (or resident) list, a start drawn uniformly over the list, a walk forward with wrap-around, the first
        // good Sim takes the role; every Sim walked past that holds a role or is valid for none leaves the list, the
        // taken one too. The list is shared by every call of one Simulate pass. The stored part (stored Sims at the
        // pass's first call, in store order: eviction stamp, group, place in the group) is kept beside it for that pass
        // and the walk runs over the joined list: EA's townie list, then the stored part.
        //
        // Odds: a stored Sim has no place in EA's list, so vanilla defines none for it. The reference [inferred] is EA's
        // scan over the list it would walk if every stored group were loaded back now in store order (eviction tick, then
        // group id within one tick, then place in the group). Loading a group back appends its household to the household list (and its Sims in group
        // order), and EA's townie list walks households in that order, so that list is EA's townie list followed by the
        // stored part in store order: the joined list here, entry for entry. The start is one uniform draw over the
        // joined count, as EA's draw over that list; each entry is classified by EA's own tests on the loaded Sim, or,
        // without a load, only where the facet row already gives EA's answer (valid for no role: drop; age and species
        // the role does not take: skip). Drops leave the joined list, as they leave EA's. A resident entry stored since
        // the pass began is loaded back in place (in vanilla it never left). The one gap: a stored Sim that cannot come
        // back now counts as a skip (mhPickFallback), where the reference would test it.

        internal sealed class Entry { public ulong Id; public SimDescription D; }
        static WeakReference sPassList;
        static readonly List<Entry> sPart = new List<Entry>();
        // Role.CreateRole is a ts3fixes swap target (DoorGen.cs): called through a delegate, never MethodInfo.Invoke.
        delegate Role CreateRoleFn(RoleData data, SimDescription d, IRoleGiver giver);
        static CreateRoleFn mCreateRole;
        static FieldInfo fRoleSim;

        // world quit and FarDesc.IndexReset (a reload without a quit): the pass state holds descriptions
        internal static void Reset() { sPassList = null; sPart.Clear(); sFailed.Clear(); FdTownieHooks.Clear(); }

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

        static void Drop(List<Entry> part, SimDescription d) { for (int i = part.Count - 1; i >= 0; i--) if (part[i].D == d || part[i].Id == d.SimDescriptionId) part.RemoveAt(i); }

        // EA's preferred-Sim try took the role: the Sim leaves the pass lists, as EA removes it from its own
        internal static void Preferred(Role made, List<SimDescription> residents, List<SimDescription> townies, List<Entry> part)
        {
            SimDescription d = fRoleSim.GetValue(made) as SimDescription;
            if (d == null) return;
            residents.Remove(d); townies.Remove(d); Drop(part, d);
        }

        // the scan of the spec above over the joined list; the role or null
        internal static Role Scan(RoleData data, IRoleGiver giver, List<SimDescription> residents, List<SimDescription> townies, List<Entry> part)
        {
            FarDesc.Count("mhTowniePick");
            bool fromResidents = data.FillRoleFrom == Role.RoleFillFrom.Residents;
            RoleScan scan = new RoleScan();
            scan.List = fromResidents ? residents : townies; scan.Part = fromResidents ? new List<Entry>() : part; scan.Data = data; scan.Giver = giver;
            int n = scan.List.Count + scan.Part.Count;
            int start = RandomUtil.GetInt(n - 1);
            List<int> drop = new List<int>();
            int took = FarDescRulesTownie.Scan(n, start, scan, drop);
            Role made = null;
            if (took >= 0)
            {
                SimDescription d = took < scan.List.Count ? scan.List[took] : scan.Part[took - scan.List.Count].D;
                made = mCreateRole(data, d, giver);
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
        static readonly FarDescRulesTownie.OneShot<int> sMode = new FarDescRulesTownie.OneShot<int>();                 // narrows the next AllTownieSimDescriptions() call once: 1 show NPC, 2 zombie, 3 chef
        static SimDescription sChef;      // mode 3: the drawn chef (null: [])
        static readonly FarDescRulesTownie.OneShot<string> sHhSite = new FarDescRulesTownie.OneShot<string>();            // narrows the next GetTownieHouseholds() call once to the household drawn for it
        static FarDescSitesTownie.Wed sWed;  // set while EA's TryHaveWedding runs

        internal static void Clear() { sMode.Disarm(); sChef = null; sHhSite.Disarm(); sWed = null; }

        public static List<SimDescription> WhereHook(Predicate<SimDescription> pred)
        {
            if (!FarDesc.FarActive || pred == null) return WhereOrig(pred);
            FarDescSitesTownie.Wed w = sWed;
            if (w != null && !w.Off)
            {
                List<SimDescription> l = FarDescSitesTownie.WeddingRead(w, pred);
                if (l != null) return l;
            }
            if (!FarDescSitesTownie.Narrowed(pred)) return WhereOrig(pred);
            try { return FarDescSitesTownie.Where(pred, WhereOrig(pred)); }
            catch (Exception e) { FarDescSitesTownie.Fail("AllTownieSimDescriptions(predicate)", e); return WhereOrig(pred); }
        }
        public static List<SimDescription> WhereOrig(Predicate<SimDescription> pred) { return null; }

        public static List<SimDescription> AllHook()
        {
            int mode;
            if (!sMode.Take(out mode) || !FarDesc.FarActive) return AllOrig();
            if (mode == 3) { SimDescription c = sChef; sChef = null; return FarDescSitesTownie.One(c); }
            try { return mode == 1 ? FarDescSitesTownie.ShowNpc(AllOrig()) : FarDescSitesTownie.Zombie(AllOrig()); }
            catch (Exception e) { FarDescSitesTownie.Fail(mode == 1 ? "NPCShowManager.GetRandomNPC" : "LunarCycleManager.PossiblySpawnZombie", e); return AllOrig(); }
        }
        public static List<SimDescription> AllOrig() { return null; }

        public static List<Household> TownHook()
        {
            string site;
            if (!sHhSite.Take(out site) || site == null || !FarDesc.FarActive) return TownOrig();
            try { return FarDescSitesTownie.OneHousehold(site, TownOrig()); }
            catch (Exception e) { FarDescSitesTownie.Fail(site, e); return TownOrig(); }
        }
        public static List<Household> TownOrig() { return null; }

        // EA's body runs; its one townie list is narrowed (nothing before it in the body asks for townies [verified])
        public static void ShowNpcHook(ref Sim npc, ref Lot lot, bool tips, bool careerLow)
        {
            if (!FarDesc.FarActive) { ShowNpcOrig(ref npc, ref lot, tips, careerLow); return; }
            sMode.Arm(1);
            try { ShowNpcOrig(ref npc, ref lot, tips, careerLow); } finally { Disarm(); }
        }
        public static void ShowNpcOrig(ref Sim npc, ref Lot lot, bool tips, bool careerLow) { }

        public static void ZombieHook()
        {
            if (!FarDesc.FarActive) { ZombieOrig(); return; }
            sMode.Arm(2);
            try { ZombieOrig(); } finally { Disarm(); }
        }
        public static void ZombieOrig() { }

        internal static void Wedding(FarDescSitesTownie.Wed w) { sWed = w; }
        internal static void Chef(SimDescription d) { sChef = d; sMode.Arm(3); }
                internal static void HouseholdFor(string site) { sHhSite.Arm(site); }
        // end of the wrapped body: a narrowed read EA never asked for is counted (a mod or callee off the expected
        // path took the read first, or EA gave up before it), then every flag clears
        internal static void Disarm()
        {
            bool unused = sMode.Disarm();
            if (sHhSite.Disarm()) unused = true;
            if (unused) FarDesc.Count("mhNarrowUnused");
            sChef = null;
        }
    }

    // EA's body runs; its townie reads are narrowed to the drawn couple and guests (FarDescSitesTownie.WeddingRead)
    public class FdWeddingHook
    {
        public bool TryHook()
        {
            if (!FarDesc.FarActive) return TryOrig();
            FdTownieHooks.Wedding(new FarDescSitesTownie.Wed());
            try { return TryOrig(); } finally { FdTownieHooks.Wedding(null); }
        }
        public bool TryOrig() { return false; }
    }

    // EA's body runs; its townie read gives [the drawn chef] or [], its townie-household read [the drawn household]
    public class FdChefHook
    {
        public SimDescription HireHook()
        {
            if (!FarDesc.FarActive) return HireOrig();
            SimDescription d;
            try { d = FarDescSitesTownie.ChefDraw((IndustrialOven)(object)this); }
            catch (Exception e) { FarDescSitesTownie.Fail("IndustrialOven.HireNewChef", e); return HireOrig(); }  // draws only so far
            FdTownieHooks.Chef(d);
            if (d == null) FdTownieHooks.HouseholdFor("IndustrialOven.HireNewChef");  // EA reads the households only to place a new chef
            try { return HireOrig(); } finally { FdTownieHooks.Disarm(); }
        }
        public SimDescription HireOrig() { return null; }
    }

    // EA's body runs; its townie-household read gives [the drawn household]
    public class FdWishHook
    {
        public SimDescription CreateHook(Sim actor)
        {
            if (!FarDesc.FarActive) return CreateOrig(actor);
            FdTownieHooks.HouseholdFor("WishingWell.WishForLove.CreateRomanticInterest");
            try { return CreateOrig(actor); } finally { FdTownieHooks.Disarm(); }
        }
        public SimDescription CreateOrig(Sim actor) { return null; }
    }

    // EA's explicit-list overload with the window over resident and stored households, then EA's NPC door
    public class FdVirtualHomeHook
    {
        public void HomeHook(List<Lot> lots, int min, int max)
        {
            if (!FarDesc.FarActive || lots != null) { HomeOrig(lots, min, max); return; }  // a given lot list: no townie rank
            Household me = (Household)(object)this;
            List<Lot> all; int lo, hi;
            if (!FarDescSitesTownie.VirtualWindow(me, out all, out lo, out hi)) { HomeOrig(null, min, max); return; }
            // EA's move-in always adds one slot entry and moves nothing out (Lot.VirtualMoveIn, Household.SetVirtualLot
            // [verified]), so the lot whose count grew is the chosen one, a re-draw into the same lot included
            int[] before = new int[all.Count];
            for (int i = 0; i < before.Length; i++) before[i] = all[i].VirtualSlotsFilled;
            HomeOrig(all, lo, hi);
            Lot into = FarDescSitesTownie.MovedInto(all, before);
            if (into != null) into.PlaceInNPCDoor(me);
        }
        public void HomeOrig(List<Lot> lots, int min, int max) { }
    }

    // EA's body runs for the preferred-Sim try (over empty pass lists, so its scan finds nothing: one draw, no change);
    // without a role from it, the scan over the joined list (FarDescSitesTownie.Scan)
    public class FdRoleHook
    {
        public Role FillHook(Role.RoleType role, IRoleGiver giver, List<SimDescription> residents, List<SimDescription> townies)
        {
            // no stored part in this pass (nothing stored when it began): EA's body
            if (FarDescSitesTownie.StoredPart(townies).Count == 0) return FillOrig(role, giver, residents, townies);
            RoleData data = RoleData.GetDataForCurrentWorld(role, true);
            if (GameUtils.IsFutureWorld() && data.UseServobot) return FillOrig(role, giver, residents, townies);  // servobots only
            // no FarActive guard on purpose: a pass that began with stored Sims keeps scanning its loaded part
            List<FarDescSitesTownie.Entry> part = FarDescSitesTownie.StoredPart(townies);
            Role made = FillOrig(role, giver, new List<SimDescription>(), new List<SimDescription>());
            try
            {
                if (made != null) { FarDescSitesTownie.Preferred(made, residents, townies, part); return made; }
                return FarDescSitesTownie.Scan(data, giver, residents, townies, part);
            }
            catch (Exception e)
            {
                FarDescSitesTownie.Fail("RoleManagerTask.Simulate", e);
                return made;  // the preferred Sim's role, or null: EA's give-up (FillRoles stops); EA's try already ran
            }
        }
        public Role FillOrig(Role.RoleType role, IRoleGiver giver, List<SimDescription> residents, List<SimDescription> townies) { return null; }
    }
}
