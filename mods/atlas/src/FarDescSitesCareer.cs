// Class (b) pick sites of the far description store, Career group (docs/045 §8.2). See FarDescSites.cs for the rules.
// Career pools interleave with fallbacks that create a household when the pool is empty (EA's "Create Household"
// story action). Here a pool is empty only when every resident candidate and every stored Sim the facet filter lets
// through was drawn and refused (rejection draw, FarDescCore.Pick / FarDescRulesCareer.DrawN), so a fallback never
// creates a household while a stored Sim would qualify; only drawn stored Sims load back. Each swap takes EA's body
// while nothing is stored (same answer, same draws). No swapped body yields [inferred: no Sleep or task wait in them or
// in the EA calls they make].
// Wrappers, not copies (the repo is public): where EA's site builds its pool and hands it to one of its own draw
// methods, the site's swap only marks the call and the draw method's swap does the stored part. That swap draws over
// EA's pool plus the stored Sims and hands each drawn candidate to EA's own draw method as a pool of one, so EA's own
// code runs every test, job change and boss/coworker assignment:
//   Career.ChooseBoss         -> Career.ChooseBossFromSet, its second call (the free adults and elders)
//   Occupation.AddCoworker()  -> Occupation.ChooseCoworkerFromSet, its first call (the free young adults and up)
//   PrivateEye.FindAndAdd...  -> PrivateEye.AddNCoworkersToLocation, its first call (the same pool, n of them)
//   Daycare household pass    -> EA's pass itself, called on one household at a time in the joined walk order
//   AddSim / AddServoBot      -> the household is drawn first (resident pool plus stored), then EA's constructor runs
//                                with Household.sHouseholdList narrowed to the stored winner when one won
// The create-a-household fallback after a draw that lost a stored candidate to a failed load is stopped by the draw
// method reporting success and the site hook reporting the slot unfilled (LostLoad).
// AcademicCareer.RefreshProfessors is the one spec rewrite (docs/045 §8.2): EA builds its pools inline from the
// household list for six degrees in a row, with no draw method or input to narrow, and a degree's pick changes the
// next degree's pools, so drawing ahead of EA's body cannot keep the odds exact.
using System;
using System.Collections.Generic;
using System.Reflection;
using Sims3.Gameplay;
using Sims3.Gameplay.Academics;
using Sims3.Gameplay.ActiveCareer.ActiveCareers;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Careers;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.StoryProgression;
using Sims3.SimIFace;
using Sims3.SimIFace.CAS;

namespace Atlas
{
    static class FarDescSitesCareer
    {
        internal const BindingFlags kInst = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;
        internal const BindingFlags kStat = BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;

        internal static void Apply()
        {
            if (!Bind()) return;  // a member missing: no swap goes in, the sites stay open (Enable=1 stands down)
            Assembly gs = typeof(StoryAction).Assembly;
            Type cp = typeof(StoryProgressionService.StoryActionCreationParams), hk = typeof(FdCareerHook);
            Type[] set = { typeof(Dictionary<SimDescription, bool>) };
            FarDesc.Site("AcademicCareer.RefreshProfessors", typeof(AcademicCareer), "RefreshProfessors", Type.EmptyTypes, hk, "RefreshProfessorsHook", "RefreshProfessorsOrig");
            FarDesc.Site("Daycare.UpdateDaycareChildren", typeof(Daycare), "AddValidDaycareChildrenFromHouseholds",
                new Type[] { typeof(List<Household>), typeof(uint).MakeByRefType(), typeof(uint).MakeByRefType(), typeof(bool) }, hk, "DaycareHook", "DaycareOrig");
            // the draw method's swap first: the site counts as hooked only when both went in
            if (FarDesc.Swap(typeof(PrivateEye), "AddNCoworkersToLocation", new Type[] { typeof(List<SimDescription>), typeof(CareerLocation), typeof(int) }, hk, "AddNHook", "AddNOrig"))
                FarDesc.Site("PrivateEye.FindAndAddFirstCoworker", typeof(PrivateEye), "FindAndAddFirstCoworker", new Type[] { typeof(CareerLocation), typeof(int) }, hk, "PrivateEyeHook", "PrivateEyeOrig");
            if (FarDesc.Swap(typeof(Career), "ChooseBossFromSet", set, hk, "BossSetHook", "BossSetOrig"))
                FarDesc.Site("Career.ChooseBoss", typeof(Career), "ChooseBoss", Type.EmptyTypes, hk, "ChooseBossHook", "ChooseBossOrig");
            if (FarDesc.Swap(typeof(Occupation), "ChooseCoworkerFromSet", set, hk, "CoworkerSetHook", "CoworkerSetOrig"))
                FarDesc.Site("Occupation.AddCoworker", typeof(Occupation), "AddCoworker", Type.EmptyTypes, hk, "AddCoworkerHook", "AddCoworkerOrig");
            FarDesc.Site("AddSim.AddSim", gs.GetType("Sims3.Gameplay.StoryProgression.AddSim+Factory"), "CreateAction", new Type[] { cp, typeof(ActionTuning) }, hk, "AddSimFactoryHook", "AddSimFactoryOrig");
            FarDesc.Site("AddServoBot.AddServoBot", gs.GetType("Sims3.Gameplay.StoryProgression.AddServoBot+Factory"), "CreateAction", new Type[] { cp, typeof(ActionTuning) }, hk, "AddServoBotFactoryHook", "AddServoBotFactoryOrig");
        }

        static bool sBound, sBindOk;
        static MethodInfo mConsider;
        static FieldInfo fProfessors, fCourseTimes, fCreateNew, fCreateId;
        static Type tCreate;

        // every member the bodies use; false (and the site takes EA's body) when one is missing
        internal static bool Bind()
        {
            if (sBound) return sBindOk;
            sBound = true;
            try
            {
                tCreate = typeof(StoryAction).Assembly.GetType("Sims3.Gameplay.StoryProgression.CreateHousehold");
                mConsider = typeof(Occupation).GetMethod("ShouldConsiderAsCoworker", kInst);
                fProfessors = typeof(AcademicCareer).GetField("sProfessors", kStat);
                fCourseTimes = typeof(AcademicCareer).GetField("kCourseStartTimes", kStat);
                if (tCreate != null) { fCreateNew = tCreate.GetField("NewHousehold", kInst); fCreateId = tCreate.GetField("HouseholdId", kInst); }
                if (mConsider == null || fProfessors == null || fCourseTimes == null || fCreateNew == null || fCreateId == null)
                { FarDesc.Say("atlas:fd ERROR step site: career members not found (no career swap, the sites stay open)"); return false; }
                sBindOk = true;
                return true;
            }
            catch (Exception e) { FarDesc.Say("atlas:fd ERROR step site: career bind " + e.GetType().Name + ": " + e.Message); return false; }
        }

        internal static bool Active() { return FarDesc.FarActive && Bind(); }

        // end of a factory run over the one-item stand-in list: the real list comes back, and any household EA added
        // to the stand-in meanwhile (none in the constructors read [verified], a mod could) is carried over and counted
        internal static void Restore(List<Household> all)
        {
            List<Household> stand = Household.sHouseholdList;
            Household.sHouseholdList = all;
            FarDesc.NarrowDepth--;
            if (stand == null || stand == all) return;
            foreach (Household h in stand)
                if (h != null && !all.Contains(h)) { all.Add(h); FarDesc.Count("mhNarrowCarried"); }
        }

        internal static bool Consider(Occupation o, SimDescription d) { return (bool)mConsider.Invoke(o, new object[] { d }); }
        internal static int CourseCount() { Array a = fCourseTimes.GetValue(null) as Array; return a != null ? a.Length : 0; }
        internal static Dictionary<AcademicDegreeNames, ulong> Professors()
        {
            Dictionary<AcademicDegreeNames, ulong> p = fProfessors.GetValue(null) as Dictionary<AcademicDegreeNames, ulong>;
            if (p == null) { p = new Dictionary<AcademicDegreeNames, ulong>(); fProfessors.SetValue(null, p); }
            return p;
        }

        // EA's fallback: a "Create Household" story action, executed; its new household or null. youngToAdult: the
        // young adults of the household spec become adults first (the professor fallback does that).
        internal static Household CreateFallbackHousehold(bool youngToAdult)
        {
            StoryAction a = StoryProgressionService.CreateAction(new StoryProgressionService.StoryActionCreationParams("Create Household"));
            if (a == null || !tCreate.IsInstanceOfType(a) || !a.IsValid()) return null;
            FarDesc.Count("mhCareerCreate");
            if (youngToAdult)
            {
                SimUtils.HouseholdCreationSpec spec = fCreateNew.GetValue(a) as SimUtils.HouseholdCreationSpec;
                if (spec != null) foreach (SimUtils.SimCreationSpec s in spec.Sims) if ((s.Age & CASAgeGenderFlags.YoungAdult) != 0) s.Age = CASAgeGenderFlags.Adult;
            }
            a.Execute();
            return Household.Find((ulong)fCreateId.GetValue(a));
        }

        // the young-adult-or-older humans of a household, in member order
        internal static List<SimDescription> YoungAdultUp(Household h)
        {
            List<SimDescription> l = new List<SimDescription>();
            if (h != null) foreach (SimDescription d in h.SimDescriptions) if (d.YoungAdultOrAbove) l.Add(d);
            return l;
        }

        internal static Dictionary<SimDescription, bool> One(SimDescription d) { Dictionary<SimDescription, bool> s = new Dictionary<SimDescription, bool>(); s.Add(d, true); return s; }

        // a human member (Household.SimDescriptions holds the humans) of a household that is not special
        internal static bool HumanOf(SimDescription d) { return d != null && d.Household != null && !d.Household.IsSpecialHousehold && d.Household.SimDescriptions.Contains(d); }

        // a loaded stored Sim is in EA's pool: human, no occupation, of the age the pool takes, from a household the
        // pool's walk lets through (`other`: not this one; `noActive`: not the active one)
        internal static bool FreeOf(SimDescription d, bool youngAdult, Household other, bool noActive)
        {
            if (!HumanOf(d) || d.Household == other || (noActive && d.Household.IsActive) || d.CareerManager == null || d.CareerManager.Occupation != null) return false;
            return youngAdult ? d.YoungAdultOrAbove : (d.Adult || d.Elder);
        }

        // StoryAction household rule of both constructors (resident or a loaded stored household)
        internal static bool ActionHousehold(Household h)
        {
            return h != null && !h.IsSpecialHousehold && !h.IsActive && h != GameStates.TravelHousehold && h.CanAddSpeciesToHousehold(CASAgeGenderFlags.Human);
        }

        // DrawN's source: resident candidates decided by the site's test; stored ones loaded first (FarDesc.LoadFar)
        internal sealed class DrawSource : FarDescCore.IPickSource
        {
            public IList<SimDescription> Residents; public Predicate<SimDescription> Test;
            public int Rand(int n) { return RandomUtil.GetInt(0, n - 1); }
            public bool AcceptResident(int i) { return Test(Residents[i]); }
            public bool AcceptFar(ulong id) { SimDescription d = FarDesc.LoadFar(id); FarDesc.Count("mhPickFar"); return d != null && Test(d); }
        }

        // the residents a sHouseholdList walk gives: humans of the households `walk` lets through that pass `rule`
        internal static List<SimDescription> Walk(Predicate<Household> walk, Predicate<SimDescription> rule)
        {
            List<SimDescription> l = new List<SimDescription>();
            foreach (Household h in Household.sHouseholdList) if (walk(h)) foreach (SimDescription d in h.SimDescriptions) if (rule(d)) l.Add(d);
            return l;
        }

        internal static int Key(string site) { return FarDesc.SiteIndex(site); }

        // an exception in a stored path: counted (mhSiteError), logged once per site; the hook then runs EA's body only
        // when nothing had changed yet (side = false)
        static readonly Dictionary<string, bool> sErrSaid = new Dictionary<string, bool>();
        internal static void SiteError(string site, Exception e)
        {
            FarDesc.Count("mhSiteError");
            if (sErrSaid.ContainsKey(site)) return;
            sErrSaid[site] = true;
            Exception x = e is TargetInvocationException && e.InnerException != null ? e.InnerException : e;
            FarDesc.Say("atlas:fd ERROR step site " + site + ": " + x.GetType().Name + ": " + x.Message);
        }

        // a pick that found nothing because a drawn stored Sim could not come back (FarDesc.LoadFailures moved): the pool
        // was not empty, so EA's create-a-household fallback must not run; the slot stays unfilled this time
        internal static bool LostLoad(int before) { if (FarDesc.LoadFailures == before) return false; FarDesc.Count("mhLoadFailSkip"); return true; }
    }

    // Swapped bodies. Instance hooks: `this` is the game object (AcademicCareer is static); stubs receive EA's bodies.
    public class FdCareerHook
    {
        // ---- AcademicCareer.RefreshProfessors (static), spec rewrite (docs/045 §8.2). What it does: every degree whose
        // recorded professor is missing, invalid or dead gets a new one. Who: uniform over the first pool tier that has
        // anyone: (0) Sims already working as professors of that degree, (1) adults and elders with no occupation,
        // (2) the young adults and up of a newly created household (its young adults made adults). Pools hold humans of
        // households that are not special, active or travelling; stored Sims join tiers 0 and 1 (rejection draw, only
        // drawn ones load). The new professor leaves any job and is enrolled for the degree by EA's own
        // EnrollSimInAcademicCareer, then promoted. If a drawn stored Sim could not come back, the degree waits (no
        // household is created for it this time). ----
        static bool sProfChanged;  // EA state changed in this refresh: EA's body must not run after an error
        public static void RefreshProfessorsHook()
        {
            if (!FarDescSitesCareer.Active()) { RefreshProfessorsOrig(); return; }
            sProfChanged = false;
            try { RefreshProfessorsStored(); }
            catch (Exception e) { FarDescSitesCareer.SiteError("AcademicCareer.RefreshProfessors", e); if (!sProfChanged) RefreshProfessorsOrig(); }
        }

        static void RefreshProfessorsStored()
        {
            FarDesc.Count("mhSiteCareer");
            Dictionary<AcademicDegreeNames, ulong> record = FarDescSitesCareer.Professors();
            List<int> vacant = FarDescRulesCareer.Vacant(1, 6, delegate(int d) {
                ulong id; record.TryGetValue((AcademicDegreeNames)d, out id);
                SimDescription cur = SimDescription.Find(id);
                return cur != null && cur.IsValidDescription && !cur.IsDead;
            });
            foreach (int d in vacant)
            {
                AcademicDegreeNames deg = (AcademicDegreeNames)d;
                SimDescription pro = (SimDescription)FarDescRulesCareer.FirstTier(3, delegate(int tier, out bool stop) { return ProfessorTier(deg, tier, out stop); });
                if (pro == null) continue;
                sProfChanged = true;
                if (pro.Occupation != null) pro.Occupation.LeaveJob(false, Career.LeaveJobReason.kTransfered);
                if (AcademicCareer.EnrollSimInAcademicCareer(pro, deg, (uint)FarDescSitesCareer.CourseCount())) pro.Occupation.PromoteSim();
            }
        }

        static int sProfLoadFails;  // FarDesc.LoadFailures when the degree's search began
        static SimDescription ProfessorTier(AcademicDegreeNames deg, int tier, out bool stop)
        {
            stop = false;
            int site = FarDescSitesCareer.Key("AcademicCareer.RefreshProfessors");
            Predicate<Household> eligible = delegate(Household h) { return !h.IsSpecialHousehold && h != Household.ActiveHousehold && !h.IsTravelHousehold; };
            if (tier == 0)
            {
                sProfLoadFails = FarDesc.LoadFailures;
                Predicate<SimDescription> teaches = delegate(SimDescription d) {
                    AcademicCareer ac = d != null ? d.OccupationAsAcademicCareer : null;
                    return ac != null && ac.IsProfessor && ac.DegreeInformation != null && ac.DegreeInformation.AcademicDegreeName == deg;
                };
                return FarDesc.Pick(site, FarDescSitesCareer.Walk(eligible, teaches), FarDescRulesCareer.InCareer(FarDescCore.Key32(OccupationNames.AcademicCareer.ToString())),
                    delegate(SimDescription d) { return FarDescSitesCareer.HumanOf(d) && eligible(d.Household) && teaches(d); });
            }
            if (tier == 1)
            {
                Predicate<SimDescription> idle = delegate(SimDescription d) { return (d.Adult || d.Elder) && d.CareerManager.Occupation == null; };
                SimDescription d1 = FarDesc.Pick(site, FarDescSitesCareer.Walk(eligible, idle), FarDescRulesCareer.AdultElderFree(),
                    delegate(SimDescription d) { return FarDescSitesCareer.HumanOf(d) && eligible(d.Household) && idle(d); });
                stop = d1 == null && FarDescSitesCareer.LostLoad(sProfLoadFails);
                return d1;
            }
            sProfChanged = true;  // a household is made from here on
            List<SimDescription> made = FarDescSitesCareer.YoungAdultUp(FarDescSitesCareer.CreateFallbackHousehold(true));
            return made.Count > 0 ? RandomUtil.GetRandomObjectFromList(made) : null;
        }
        public static void RefreshProfessorsOrig() { }

        // ---- Daycare household pass (AddValidDaycareChildrenFromHouseholds; the caller shuffled the list, EA walks it
        // from its end). Wrapper: stored households take uniform random places in that walk (NextFrom, decided as the
        // walk goes) and every household, resident or loaded, goes to EA's own pass as a list of one, so EA runs every
        // test and add. A stored household has no home lot: it takes part only in the pass that allows townies, and only
        // with a toddler or child member (facets); it loads when the walk reaches it. EA's pass stops once nothing is
        // wanted (its add returns true only then), and so does the walk. ----
        public void DaycareHook(List<Household> households, ref uint nToddlers, ref uint nChildren, bool allowTownies)
        {
            if (!allowTownies || !FarDescSitesCareer.Active()) { DaycareOrig(households, ref nToddlers, ref nChildren, allowTownies); return; }
            if (nToddlers + nChildren == 0) return;
            bool side = false;
            try { DaycareStored(households, ref nToddlers, ref nChildren, ref side); }
            catch (Exception e) { FarDescSitesCareer.SiteError("Daycare.UpdateDaycareChildren", e); if (!side) DaycareOrig(households, ref nToddlers, ref nChildren, allowTownies); }
        }

        void DaycareStored(List<Household> households, ref uint nToddlers, ref uint nChildren, ref bool side)
        {
            FarDesc.Count("mhSiteCareer");
            // one Sim id per stored household with a toddler or child member, in store order
            List<ulong> stored = new List<ulong>(); Dictionary<uint, bool> seen = new Dictionary<uint, bool>();
            FarDescCore.FacetFilter kids = FarDescRulesCareer.Kids();
            foreach (ulong id in FarDesc.FarSimIds())
            {
                FarDescCore.Facets f;
                if (FarDesc.FacetOf(id, out f) && kids.Accepts(f) && !seen.ContainsKey(f.HouseholdKey)) { seen[f.HouseholdKey] = true; stored.Add(id); }
            }
            if (stored.Count == 0) { DaycareOrig(households, ref nToddlers, ref nChildren, true); return; }
            List<Household> one = new List<Household>(1);
            int num = households.Count - 1;
            while ((num >= 0 || stored.Count > 0) && nToddlers + nChildren > 0)
            {
                Household h;
                int k = FarDescRulesCareer.NextFrom(num + 1, stored.Count, delegate(int n) { return RandomUtil.GetInt(0, n - 1); });
                if (k >= 0)
                {
                    SimDescription d = FarDesc.LoadFar(stored[k]); stored.RemoveAt(k);
                    FarDesc.Count("mhPickFar");
                    h = d != null ? d.Household : null;
                    if (h == null) continue;
                }
                else { h = households[num]; households.RemoveAt(num); num--; }  // EA takes each walked household off the caller's list
                side = true;
                one.Clear(); one.Add(h);
                DaycareOrig(one, ref nToddlers, ref nChildren, true);
            }
        }
        public void DaycareOrig(List<Household> households, ref uint nToddlers, ref uint nChildren, bool allowTownies) { }

        // ---- PrivateEye.FindAndAddFirstCoworker: wrapper. EA's first AddNCoworkersToLocation call gets its pool (young
        // adults and up with no occupation from households not special or active); the swap draws without replacement
        // over that pool plus the stored Sims (DrawN) and hands each drawn one the career considers to EA's own method as
        // a pool of one. ----
        static FarDescRulesCareer.Call sPe;
        public bool PrivateEyeHook(CareerLocation location, int numToAdd)
        {
            if (!FarDescSitesCareer.Active()) return PrivateEyeOrig(location, numToAdd);
            FarDescRulesCareer.Call c = new FarDescRulesCareer.Call { Self = this, Prev = sPe };
            sPe = c;
            try { bool r = PrivateEyeOrig(location, numToAdd); return r && !c.Lost; }
            finally { sPe = c.Prev; }
        }
        public bool PrivateEyeOrig(CareerLocation location, int numToAdd) { return false; }

        public int AddNHook(List<SimDescription> pool, CareerLocation location, int numToAdd)
        {
            FarDescRulesCareer.Call c = FarDescRulesCareer.Stage(sPe, this, 0);
            List<ulong> far = c != null ? FarDesc.FarMatching(FarDescRulesCareer.YoungAdultUpFree()) : null;
            if (far == null || far.Count == 0 || numToAdd <= 0) return AddNOrig(pool, location, numToAdd);
            bool side = false;
            try
            {
                FarDesc.Count("mhSiteCareer");
                Dictionary<SimDescription, bool> inPool = new Dictionary<SimDescription, bool>();
                foreach (SimDescription d in pool) inPool[d] = true;
                List<SimDescription> res = new List<SimDescription>(pool);
                List<SimDescription> single = new List<SimDescription>(1);
                FarDescSitesCareer.DrawSource src = new FarDescSitesCareer.DrawSource { Residents = res, Test = delegate(SimDescription d) {
                    if (!inPool.ContainsKey(d) && !FarDescSitesCareer.FreeOf(d, true, null, true)) return false;
                    if (!FarDescSitesCareer.Consider(location.Career, d)) return false;  // EA's method would draw it forever when alone
                    side = true;
                    single.Clear(); single.Add(d);
                    return AddNOrig(single, location, 1) == 0;
                } };
                int lf = FarDesc.LoadFailures;
                int left = FarDescRulesCareer.DrawN(res.Count, far, src, numToAdd, new int[res.Count + far.Count]);
                if (left > 0 && FarDescSitesCareer.LostLoad(lf)) { c.Lost = true; return 0; }  // no created household this time
                return left;
            }
            catch (Exception e)
            {
                FarDescSitesCareer.SiteError("PrivateEye.FindAndAddFirstCoworker", e);
                if (!side) return AddNOrig(pool, location, numToAdd);
                c.Lost = true; return 0;
            }
        }
        public int AddNOrig(List<SimDescription> pool, CareerLocation location, int numToAdd) { return numToAdd; }

        // ---- Career.ChooseBoss: wrapper. EA's second ChooseBossFromSet call gets the free adults and elders of
        // households not special or the owner's; the swap draws over that set plus the stored Sims (rejection, Pick)
        // and hands each drawn one to EA's own method as a set of one (EA's job change and SetBoss). ----
        static FarDescRulesCareer.Call sBoss;
        public void ChooseBossHook()
        {
            if (!FarDescSitesCareer.Active()) { ChooseBossOrig(); return; }
            FarDescRulesCareer.Call c = new FarDescRulesCareer.Call { Self = this, Prev = sBoss };
            sBoss = c;
            try { ChooseBossOrig(); }
            finally { sBoss = c.Prev; }
        }
        public void ChooseBossOrig() { }

        public bool BossSetHook(Dictionary<SimDescription, bool> candidates)
        {
            FarDescRulesCareer.Call c = FarDescRulesCareer.Stage(sBoss, this, 1);
            if (c == null || FarDesc.FarMatching(FarDescRulesCareer.AdultElderFree()).Count == 0) return BossSetOrig(candidates);
            Household own = ((Career)(object)this).OwnerDescription.Household;
            bool side = false;
            try
            {
                FarDesc.Count("mhSiteCareer");
                int lf = FarDesc.LoadFailures;
                SimDescription pick = FarDesc.Pick(FarDescSitesCareer.Key("Career.ChooseBoss"), new List<SimDescription>(candidates.Keys), FarDescRulesCareer.AdultElderFree(), delegate(SimDescription d) {
                    if (!candidates.ContainsKey(d) && !FarDescSitesCareer.FreeOf(d, false, own, false)) return false;
                    side = true;
                    return BossSetOrig(FarDescSitesCareer.One(d));
                });
                if (pick != null) return true;
                if (FarDescSitesCareer.LostLoad(lf)) { c.Lost = true; return true; }  // no boss this time, no created household; EA asks again later
                return false;
            }
            catch (Exception e)
            {
                FarDescSitesCareer.SiteError("Career.ChooseBoss", e);
                if (!side) return BossSetOrig(candidates);
                c.Lost = true; return true;
            }
        }
        public bool BossSetOrig(Dictionary<SimDescription, bool> candidates) { return false; }

        // ---- Occupation.AddCoworker() (base; Career and LawEnforcement call it last): wrapper. EA's first
        // ChooseCoworkerFromSet call gets the free young adults and up of households not special or the owner's; the
        // swap draws over that set plus the stored Sims and hands each drawn one the career considers to EA's own method
        // as a set of one. ----
        static FarDescRulesCareer.Call sCo;
        public bool AddCoworkerHook()
        {
            if (!FarDescSitesCareer.Active()) return AddCoworkerOrig();
            FarDescRulesCareer.Call c = new FarDescRulesCareer.Call { Self = this, Prev = sCo };
            sCo = c;
            try { bool r = AddCoworkerOrig(); return r && !c.Lost; }
            finally { sCo = c.Prev; }
        }
        public bool AddCoworkerOrig() { return false; }

        public bool CoworkerSetHook(Dictionary<SimDescription, bool> candidates)
        {
            FarDescRulesCareer.Call c = FarDescRulesCareer.Stage(sCo, this, 0);
            if (c == null || FarDesc.FarMatching(FarDescRulesCareer.YoungAdultUpFree()).Count == 0) return CoworkerSetOrig(candidates);
            Occupation o = (Occupation)(object)this;
            Household own = o.OwnerDescription.Household;
            bool side = false;
            try
            {
                FarDesc.Count("mhSiteCareer");
                int lf = FarDesc.LoadFailures;
                SimDescription pick = FarDesc.Pick(FarDescSitesCareer.Key("Occupation.AddCoworker"), new List<SimDescription>(candidates.Keys), FarDescRulesCareer.YoungAdultUpFree(), delegate(SimDescription d) {
                    if (!candidates.ContainsKey(d) && !FarDescSitesCareer.FreeOf(d, true, own, false)) return false;
                    if (!FarDescSitesCareer.Consider(o, d)) return false;  // EA's method would draw it forever when alone
                    side = true;
                    return CoworkerSetOrig(FarDescSitesCareer.One(d));
                });
                if (pick != null) return true;
                if (FarDescSitesCareer.LostLoad(lf)) { c.Lost = true; return true; }  // none added this time, no created household
                return false;
            }
            catch (Exception e)
            {
                FarDescSitesCareer.SiteError("Occupation.AddCoworker", e);
                if (!side) return CoworkerSetOrig(candidates);
                c.Lost = true; return true;
            }
        }
        public bool CoworkerSetOrig(Dictionary<SimDescription, bool> candidates) { return false; }

        // ---- AddSim / AddServoBot factories (`this` is the private Factory): wrapper. The household is drawn first,
        // uniform over the constructor's resident pool plus every stored household (rejection over the stored ones).
        // A resident win (or nothing) runs EA's factory as is: its constructor draws uniformly over the same resident
        // pool, so the odds stay exact. A stored win runs EA's factory with Household.sHouseholdList narrowed to the
        // loaded winner for the constructor's duration, so EA's constructor makes all its own choices for it (the
        // constructors read the list only for that pick [verified, decompile: the constructors, FindPartner,
        // CanParticipateInPregnancy, ChooseParents, Normalize]). ----
        public StoryAction AddSimFactoryHook(StoryProgressionService.StoryActionCreationParams p, ActionTuning tuning)
        {
            if (!FarDescSitesCareer.Active()) return AddSimFactoryOrig(p, tuning);
            Household win = null;
            try
            {
                List<Household> res = new List<Household>();
                foreach (Household h in Household.sHouseholdList) if (FarDescSitesCareer.ActionHousehold(h)) res.Add(h);
                win = StoredWin("AddSim.AddSim", res, delegate(Household h) { return FarDescSitesCareer.ActionHousehold(h); });
            }
            catch (Exception e) { FarDescSitesCareer.SiteError("AddSim.AddSim", e); win = null; }  // EA's own pick
            if (win == null) return AddSimFactoryOrig(p, tuning);
            List<Household> all = Household.sHouseholdList;
            Household.sHouseholdList = new List<Household>(new Household[] { win });
            FarDesc.NarrowDepth++;
            try { return AddSimFactoryOrig(p, tuning); }
            finally { FarDescSitesCareer.Restore(all); }
        }
        public StoryAction AddSimFactoryOrig(StoryProgressionService.StoryActionCreationParams p, ActionTuning tuning) { return null; }

        public StoryAction AddServoBotFactoryHook(StoryProgressionService.StoryActionCreationParams p, ActionTuning tuning)
        {
            if (!FarDescSitesCareer.Active()) return AddServoBotFactoryOrig(p, tuning);
            Household win = null;
            try
            {
                List<Household> res = new List<Household>();
                foreach (Household h in Household.sHouseholdList)
                {
                    if (!FarDescSitesCareer.ActionHousehold(h)) continue;
                    if (h.LotHome == null) { res.Add(h); continue; }
                    Lot.LotMetrics m = new Lot.LotMetrics();
                    h.LotHome.GetLotMetrics(ref m);
                    if (m.HasBotBed) res.Add(h);
                }
                // a stored household has no home lot: the constructor takes it without the bot-bed test
                win = StoredWin("AddServoBot.AddServoBot", res, delegate(Household h) { return FarDescSitesCareer.ActionHousehold(h) && h.LotHome == null; });
            }
            catch (Exception e) { FarDescSitesCareer.SiteError("AddServoBot.AddServoBot", e); win = null; }
            if (win == null) return AddServoBotFactoryOrig(p, tuning);
            List<Household> all = Household.sHouseholdList;
            Household.sHouseholdList = new List<Household>(new Household[] { win });
            FarDesc.NarrowDepth++;
            try { return AddServoBotFactoryOrig(p, tuning); }
            finally { FarDescSitesCareer.Restore(all); }
        }
        public StoryAction AddServoBotFactoryOrig(StoryProgressionService.StoryActionCreationParams p, ActionTuning tuning) { return null; }

        // One draw over the constructor's resident pool plus every stored household: null when a resident wins (EA's
        // constructor then draws over the same pool) or nothing qualifies, else the loaded stored household that won.
        static Household StoredWin(string site, List<Household> res, Predicate<Household> storedRule)
        {
            if (FarDesc.FarHouseholdKeys().Count == 0) return null;
            FarDesc.Count("mhSiteCareer");
            Household w = FarDesc.PickHousehold(site, res, delegate(Household h) { return res.Contains(h) || storedRule(h); });
            return w != null && !res.Contains(w) ? w : null;
        }
    }
}
