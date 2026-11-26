// Class (b) pick sites of the far description store, Career group (docs/045 §8.2). See FarDescSites.cs for the rules.
// Career pools interleave with fallbacks that create a household when the pool is empty (EA's "Create Household"
// story action). Here a pool is empty only when every resident candidate and every stored Sim the facet filter lets
// through was drawn and refused (rejection draw, FarDescCore.Pick / FarDescRulesCareer.DrawN), so a fallback never
// creates a household while a stored Sim would qualify; only drawn stored Sims load back. Each swap takes EA's body
// while nothing is stored (same answer, same draws). Rules written from the behaviour (Steam 1.67 decompile, read
// only); private members bound once through reflection. No swapped body yields [inferred: no Sleep or task wait in
// them or in the EA calls they make that EA's bodies do not make too].
// StoryAction constructors (AddSim, AddServoBot): the household pick runs inside the constructor, so the swap is on
// each action's factory (Factory.CreateAction, an ordinary method; FreezeSwap swaps MethodInfo only). The factory runs
// EA's constructor (a uniform pick over the resident pool R), then draws once over R plus every stored household
// (rejection over the stored ones): a resident win keeps the constructor's own pick (uniform over R, independent of
// the draw), a stored win loads that household and redoes the constructor's choices for it. Exact odds; the
// constructor's draws are spent either way.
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
            Type cp = typeof(StoryProgressionService.StoryActionCreationParams);
            FarDesc.Site("AcademicCareer.RefreshProfessors", typeof(AcademicCareer), "RefreshProfessors", Type.EmptyTypes, typeof(FdCareerHook), "RefreshProfessorsHook", "RefreshProfessorsOrig");
            FarDesc.Site("Daycare.UpdateDaycareChildren", typeof(Daycare), "AddValidDaycareChildrenFromHouseholds",
                new Type[] { typeof(List<Household>), typeof(uint).MakeByRefType(), typeof(uint).MakeByRefType(), typeof(bool) }, typeof(FdCareerHook), "DaycareHook", "DaycareOrig");
            FarDesc.Site("PrivateEye.FindAndAddFirstCoworker", typeof(PrivateEye), "FindAndAddFirstCoworker", new Type[] { typeof(CareerLocation), typeof(int) }, typeof(FdCareerHook), "PrivateEyeHook", "PrivateEyeOrig");
            FarDesc.Site("Career.ChooseBoss", typeof(Career), "ChooseBoss", Type.EmptyTypes, typeof(FdCareerHook), "ChooseBossHook", "ChooseBossOrig");
            FarDesc.Site("Occupation.AddCoworker", typeof(Occupation), "AddCoworker", Type.EmptyTypes, typeof(FdCareerHook), "AddCoworkerHook", "AddCoworkerOrig");
            FarDesc.Site("AddSim.AddSim", gs.GetType("Sims3.Gameplay.StoryProgression.AddSim+Factory"), "CreateAction", new Type[] { cp, typeof(ActionTuning) }, typeof(FdCareerHook), "AddSimFactoryHook", "AddSimFactoryOrig");
            FarDesc.Site("AddServoBot.AddServoBot", gs.GetType("Sims3.Gameplay.StoryProgression.AddServoBot+Factory"), "CreateAction", new Type[] { cp, typeof(ActionTuning) }, typeof(FdCareerHook), "AddServoBotFactoryHook", "AddServoBotFactoryOrig");
        }

        static bool sBound;
        static MethodInfo mRemoveInvalid, mChooseBossFromSet, mChooseCoworkerFromSet, mAddCoworker0, mConsider, mParams, mAddN, mDaycareOne,
            mCanParticipate, mFindPartner;
        static FieldInfo fProfessors, fCourseTimes, fCreateNew, fCreateId, fSimHh, fSimSpec, fSimMom, fSimDad, fBotHh, fBotSpec;
        static Type tCreate, tAddSim, tAddBot;

        // every member the bodies use; false (and the site takes EA's body) when one is missing
        internal static bool Bind()
        {
            if (sBound) return mDaycareOne != null;
            sBound = true;
            try
            {
                Assembly gs = typeof(StoryAction).Assembly;
                tCreate = gs.GetType("Sims3.Gameplay.StoryProgression.CreateHousehold");
                tAddSim = gs.GetType("Sims3.Gameplay.StoryProgression.AddSim");
                tAddBot = gs.GetType("Sims3.Gameplay.StoryProgression.AddServoBot");
                mRemoveInvalid = typeof(Occupation).GetMethod("RemoveInvalidCoworkers", kInst, null, Type.EmptyTypes, null);
                mAddCoworker0 = typeof(Occupation).GetMethod("AddCoworker", kInst, null, Type.EmptyTypes, null);
                mChooseCoworkerFromSet = typeof(Occupation).GetMethod("ChooseCoworkerFromSet", kInst);
                mConsider = typeof(Occupation).GetMethod("ShouldConsiderAsCoworker", kInst);
                mParams = typeof(Occupation).GetMethod("OccupationParametersForCoworker", kInst);
                mChooseBossFromSet = typeof(Career).GetMethod("ChooseBossFromSet", kInst);
                mAddN = typeof(PrivateEye).GetMethod("AddNCoworkersToLocation", kInst);
                fProfessors = typeof(AcademicCareer).GetField("sProfessors", kStat);
                fCourseTimes = typeof(AcademicCareer).GetField("kCourseStartTimes", kStat);
                fCreateNew = tCreate.GetField("NewHousehold", kInst); fCreateId = tCreate.GetField("HouseholdId", kInst);
                mCanParticipate = tAddSim.GetMethod("CanParticipateInPregnancy", kStat);
                mFindPartner = tAddSim.GetMethod("FindPartner", kInst);
                fSimHh = tAddSim.GetField("mHouseholdId", kInst); fSimSpec = tAddSim.GetField("mSim", kInst);
                fSimMom = tAddSim.GetField("mMom", kInst); fSimDad = tAddSim.GetField("mDad", kInst);
                fBotHh = tAddBot.GetField("mHouseholdId", kInst); fBotSpec = tAddBot.GetField("mSim", kInst);
                MethodInfo one = typeof(Daycare).GetMethod("AddValidDaycareChildrenFromHousehold", kInst);
                if (mRemoveInvalid == null || mAddCoworker0 == null || mChooseCoworkerFromSet == null || mConsider == null || mParams == null || mChooseBossFromSet == null
                    || mAddN == null || fProfessors == null || fCourseTimes == null || fCreateNew == null || fCreateId == null || mCanParticipate == null || mFindPartner == null
                    || fSimHh == null || fSimSpec == null || fSimMom == null || fSimDad == null || fBotHh == null || fBotSpec == null || one == null)
                { FarDesc.Say("atlas:fd ERROR step site: career members not found (no career swap, the sites stay open)"); return false; }
                mDaycareOne = one;
                return true;
            }
            catch (Exception e) { FarDesc.Say("atlas:fd ERROR step site: career bind " + e.GetType().Name + ": " + e.Message); return false; }
        }

        internal static bool Active() { return FarDesc.FarActive && Bind(); }

        internal static bool Consider(Occupation o, SimDescription d) { return (bool)mConsider.Invoke(o, new object[] { d }); }
        internal static AcquireOccupationParameters CoworkerParams(Occupation o) { return (AcquireOccupationParameters)mParams.Invoke(o, null); }
        internal static void RemoveInvalidCoworkers(Occupation o) { mRemoveInvalid.Invoke(o, null); }
        internal static bool AddCoworkerVirtual(Occupation o) { return (bool)mAddCoworker0.Invoke(o, null); }  // Invoke dispatches virtually
        internal static bool ChooseBossFromSet(Career c, Dictionary<SimDescription, bool> set) { return (bool)mChooseBossFromSet.Invoke(c, new object[] { set }); }
        internal static bool ChooseCoworkerFromSet(Occupation o, Dictionary<SimDescription, bool> set) { return (bool)mChooseCoworkerFromSet.Invoke(o, new object[] { set }); }
        internal static int AddN(PrivateEye pe, List<SimDescription> list, CareerLocation loc, int n) { return (int)mAddN.Invoke(pe, new object[] { list, loc, n }); }
        internal static int CourseCount() { Array a = fCourseTimes.GetValue(null) as Array; return a != null ? a.Length : 0; }
        internal static Dictionary<AcademicDegreeNames, ulong> Professors()
        {
            Dictionary<AcademicDegreeNames, ulong> p = fProfessors.GetValue(null) as Dictionary<AcademicDegreeNames, ulong>;
            if (p == null) { p = new Dictionary<AcademicDegreeNames, ulong>(); fProfessors.SetValue(null, p); }
            return p;
        }
        internal static bool DaycareOne(Daycare dc, Household h, ref uint t, ref uint c)
        {
            object[] a = { h, t, c };
            bool r = (bool)mDaycareOne.Invoke(dc, a);
            t = (uint)a[1]; c = (uint)a[2];
            return r;
        }
        internal static bool CanParticipate(SimDescription d, bool checkPartner, bool forcePartner) { return (bool)mCanParticipate.Invoke(null, new object[] { d, checkPartner, forcePartner }); }

        // EA's fallback: a "Create Household" story action, executed; its new household or null. youngToAdult: the
        // young adults of the household spec become adults first (the boss and professor fallbacks do that).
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

        internal static Dictionary<SimDescription, bool> Set(List<SimDescription> l)
        {
            Dictionary<SimDescription, bool> s = new Dictionary<SimDescription, bool>();
            foreach (SimDescription d in l) s.Add(d, true);
            return s;
        }

        // a human member (Household.SimDescriptions holds the humans) of a household that is not special
        internal static bool HumanOf(SimDescription d) { return d != null && d.Household != null && !d.Household.IsSpecialHousehold && d.Household.SimDescriptions.Contains(d); }

        // add the stored households' new action fields after a stored win (AddSim and AddServoBot factories)
        internal static void AddSimFor(StoryAction a, Household h, bool forceBaby)
        {
            SimUtils.SimCreationSpec spec = new SimUtils.SimCreationSpec();
            fSimHh.SetValue(a, h.HouseholdId); fSimSpec.SetValue(a, spec); fSimMom.SetValue(a, 0UL); fSimDad.SetValue(a, 0UL);
            List<SimDescription> parents = new List<SimDescription>();
            foreach (SimDescription d in h.SimDescriptions) if (CanParticipate(d, true, true)) parents.Add(d);
            if (parents.Count < 1) foreach (SimDescription d in h.SimDescriptions) if (CanParticipate(d, true, false)) parents.Add(d);
            SimDescription dad, mom;
            SimUtils.SimCreationSpec.ChooseParents(parents, out dad, out mom);
            if (mom == null && dad != null && dad.Partner == null) mom = mFindPartner.Invoke(a, new object[] { dad }) as SimDescription;
            if (dad == null && mom != null && mom.Partner == null) dad = mFindPartner.Invoke(a, new object[] { mom }) as SimDescription;
            if (forceBaby) spec.Age = CASAgeGenderFlags.Baby;
            if (GameUtils.IsOnVacation())
            {
                spec.Age &= ~(CASAgeGenderFlags.Baby | CASAgeGenderFlags.Toddler);
                if ((spec.Age & CASAgeGenderFlags.AgeMask) == 0) spec.Age |= CASAgeGenderFlags.Child;
            }
            else if (GameUtils.IsUniversityWorld()) spec.Age = CASAgeGenderFlags.YoungAdult;
            spec.Normalize();
            if (mom != null) fSimMom.SetValue(a, mom.SimDescriptionId);
            if (dad != null) fSimDad.SetValue(a, dad.SimDescriptionId);
        }

        internal static void AddServoBotFor(StoryAction a, Household h)
        {
            SimUtils.SimCreationSpec spec = new SimUtils.SimCreationSpec();
            fBotHh.SetValue(a, h.HouseholdId); fBotSpec.SetValue(a, spec);
            spec.Age = CASAgeGenderFlags.Adult;
            spec.IsEP11Bot = true;
            spec.Gender = RandomUtil.CoinFlip() ? CASAgeGenderFlags.Female : CASAgeGenderFlags.Male;
            spec.Normalize();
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
        // ---- AcademicCareer.RefreshProfessors (static): per degree, a professor of it, else an adult or elder with no
        // occupation, else a created household's young adults; the pick is uniform over the first non-empty pool ----
        public static void RefreshProfessorsHook()
        {
            if (!FarDescSitesCareer.Active()) { RefreshProfessorsOrig(); return; }
            bool side = false;
            try { RefreshProfessorsStored(ref side); }
            catch (Exception e) { FarDescSitesCareer.SiteError("AcademicCareer.RefreshProfessors", e); if (!side) RefreshProfessorsOrig(); }
        }

        static void RefreshProfessorsStored(ref bool side)
        {
            FarDesc.Count("mhSiteCareer");
            Dictionary<AcademicDegreeNames, ulong> prof = FarDescSitesCareer.Professors();
            int site = FarDescSitesCareer.Key("AcademicCareer.RefreshProfessors");
            for (int i = 1; i < 7; i++)
            {
                AcademicDegreeNames deg = (AcademicDegreeNames)i;
                ulong id; prof.TryGetValue(deg, out id);
                SimDescription cur = SimDescription.Find(id);
                if (cur != null && cur.IsValidDescription && !cur.IsDead) continue;
                Predicate<Household> walk = delegate(Household h) { return !h.IsSpecialHousehold && h != Household.ActiveHousehold && !h.IsTravelHousehold; };
                Predicate<SimDescription> isProf = delegate(SimDescription d) {
                    AcademicCareer ac = d != null ? d.OccupationAsAcademicCareer : null;
                    return ac != null && ac.IsProfessor && ac.DegreeInformation != null && ac.DegreeInformation.AcademicDegreeName == deg;
                };
                Predicate<SimDescription> isFree = delegate(SimDescription d) { return (d.Adult || d.Elder) && d.CareerManager.Occupation == null; };
                int lf = FarDesc.LoadFailures;
                SimDescription pick = FarDesc.Pick(site, FarDescSitesCareer.Walk(walk, isProf), FarDescRulesCareer.InCareer(FarDescCore.Key32(OccupationNames.AcademicCareer.ToString())),
                    delegate(SimDescription d) { return FarDescSitesCareer.HumanOf(d) && walk(d.Household) && isProf(d); });
                if (pick == null)
                    pick = FarDesc.Pick(site, FarDescSitesCareer.Walk(walk, isFree), FarDescRulesCareer.AdultElderFree(),
                        delegate(SimDescription d) { return FarDescSitesCareer.HumanOf(d) && walk(d.Household) && isFree(d); });
                if (pick == null && FarDescSitesCareer.LostLoad(lf)) continue;
                side = true;  // from here EA's state changes (household made, job left, enrolled)
                if (pick == null)
                {
                    List<SimDescription> made = FarDescSitesCareer.YoungAdultUp(FarDescSitesCareer.CreateFallbackHousehold(true));
                    if (made.Count > 0) pick = RandomUtil.GetRandomObjectFromList(made);
                }
                if (pick == null) continue;
                if (pick.Occupation != null) pick.Occupation.LeaveJob(false, Career.LeaveJobReason.kTransfered);
                if (AcademicCareer.EnrollSimInAcademicCareer(pick, deg, (uint)FarDescSitesCareer.CourseCount())) pick.Occupation.PromoteSim();
            }
        }
        public static void RefreshProfessorsOrig() { }

        // ---- Daycare.UpdateDaycareChildren: the swap is on its household pass (AddValidDaycareChildrenFromHouseholds).
        // EA shuffles the whole household list, takes children from households with a home lot, then from every
        // other one. Stored households have no home lot, so the first pass never sees them; in the second pass they
        // sit at uniform random places of EA's shuffled list (NextFrom: a uniform interleave, decided as the walk goes).
        // Only stored households with a toddler or child (facets) take part: the others add nothing, and a stored
        // household is loaded only when the walk reaches it. ----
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
            Daycare self = (Daycare)(object)this;
            Sim owner = self.OwnerSim;
            // one Sim id per stored household with a toddler or child member, in store order
            List<ulong> stored = new List<ulong>(); Dictionary<uint, bool> seen = new Dictionary<uint, bool>();
            FarDescCore.FacetFilter kids = FarDescRulesCareer.Kids();
            foreach (ulong id in FarDesc.FarSimIds())
            {
                FarDescCore.Facets f;
                if (FarDesc.FacetOf(id, out f) && kids.Accepts(f) && !seen.ContainsKey(f.HouseholdKey)) { seen[f.HouseholdKey] = true; stored.Add(id); }
            }
            int num = households.Count - 1;
            while (num >= 0 || stored.Count > 0)
            {
                int k = FarDescRulesCareer.NextFrom(num + 1, stored.Count, delegate(int n) { return RandomUtil.GetInt(0, n - 1); });
                if (k >= 0)
                {
                    ulong id = stored[k]; stored.RemoveAt(k);
                    SimDescription d = FarDesc.LoadFar(id);
                    FarDesc.Count("mhPickFar");
                    Household sh = d != null ? d.Household : null;
                    if (sh == null || sh == owner.Household || sh.IsSpecialHousehold) continue;
                    side = true;
                    if (FarDescSitesCareer.DaycareOne(self, sh, ref nToddlers, ref nChildren)) break;
                    continue;
                }
                Household h = households[num];
                side = true;  // the caller's list shrinks from here
                households.RemoveAt(num);
                num--;
                if (h == owner.Household || h.IsSpecialHousehold) continue;
                if (FarDescSitesCareer.DaycareOne(self, h, ref nToddlers, ref nChildren)) break;
            }
        }
        public void DaycareOrig(List<Household> households, ref uint nToddlers, ref uint nChildren, bool allowTownies) { }

        // ---- PrivateEye.FindAndAddFirstCoworker: numToAdd young adults or older with no occupation from every
        // household but special and active ones, drawn without replacement (DrawN), each one the career considers and
        // that takes the job counts; then a created household's young adults ----
        public bool PrivateEyeHook(CareerLocation location, int numToAdd)
        {
            if (!FarDescSitesCareer.Active()) return PrivateEyeOrig(location, numToAdd);
            bool side = false;
            try { return PrivateEyeStored(location, numToAdd, ref side); }
            catch (Exception e) { FarDescSitesCareer.SiteError("PrivateEye.FindAndAddFirstCoworker", e); return side ? false : PrivateEyeOrig(location, numToAdd); }
        }

        bool PrivateEyeStored(CareerLocation location, int numToAdd, ref bool side)
        {
            FarDesc.Count("mhSiteCareer");
            PrivateEye self = (PrivateEye)(object)this;
            Predicate<Household> walk = delegate(Household h) { return !h.IsSpecialHousehold && !h.IsActive; };
            Predicate<SimDescription> free = delegate(SimDescription d) { return d.YoungAdultOrAbove && d.CareerManager.Occupation == null; };
            List<SimDescription> res = FarDescSitesCareer.Walk(walk, free);
            List<ulong> far = FarDesc.FarMatching(FarDescRulesCareer.YoungAdultUpFree());
            bool sideFlag = false;
            FarDescSitesCareer.DrawSource src = new FarDescSitesCareer.DrawSource { Residents = res, Test = delegate(SimDescription d) {
                if (!FarDescSitesCareer.HumanOf(d) || !walk(d.Household) || !free(d) || !FarDescSitesCareer.Consider(location.Career, d)) return false;
                sideFlag = true;
                return d.AcquireOccupation(new AcquireOccupationParameters(location, false, true));
            } };
            int lf = FarDesc.LoadFailures;
            try { numToAdd = FarDescRulesCareer.DrawN(res.Count, far, src, numToAdd, new int[res.Count + far.Count]); }
            finally { side |= sideFlag; }
            if (numToAdd == 0) return true;
            if (FarDescSitesCareer.LostLoad(lf)) return false;  // not all filled this time
            side = true;
            Household made = FarDescSitesCareer.CreateFallbackHousehold(false);
            if (made == null) return false;
            return FarDescSitesCareer.AddN(self, FarDescSitesCareer.YoungAdultUp(made), location, numToAdd) == 0;
        }
        public bool PrivateEyeOrig(CareerLocation location, int numToAdd) { return false; }

        // ---- Career.ChooseBoss: the former boss when still at this location; else a worker of the location; else one
        // of another location (EA's set draw); else a coworker becomes boss; else an adult or elder with no
        // occupation from every household but special ones and the owner's (rejection draw over resident and
        // stored); else a created household's young adults ----
        public void ChooseBossHook()
        {
            if (!FarDescSitesCareer.Active()) { ChooseBossOrig(); return; }
            bool side = false;
            try { ChooseBossStored(ref side); }
            catch (Exception e) { FarDescSitesCareer.SiteError("Career.ChooseBoss", e); if (!side) ChooseBossOrig(); }
        }

        void ChooseBossStored(ref bool side)
        {
            FarDesc.Count("mhSiteCareer");
            Career c = (Career)(object)this;
            SimDescription former = c.FormerBoss;
            if (former != null && former.IsValidDescription && (!former.IsGhost || former.IsPlayableGhost) && former.CareerManager != null && former.CareerManager.Occupation != null)
            {
                Career fc = former.CareerManager.OccupationAsCareer;
                if (fc != null && fc.CareerLoc == c.CareerLoc) { side = true; c.SetBoss(former); return; }
            }
            Household own = c.OwnerDescription.Household;
            Dictionary<SimDescription, bool> set = new Dictionary<SimDescription, bool>();
            side = true;  // EA's own clean-up of the coworker and worker lists changes state from here
            FarDescSitesCareer.RemoveInvalidCoworkers(c);
            c.CareerLoc.CheckWorkers();
            foreach (SimDescription w in c.CareerLoc.Workers) if (w.IsValidDescription && w.Household != own) set.Add(w, true);
            foreach (SimDescription w in c.Coworkers) set.Remove(w);
            if (set.Count > 0) { c.SetBoss(RandomUtil.GetRandomObjectFromList(new List<SimDescription>(set.Keys))); return; }
            set.Clear();
            foreach (CareerLocation loc in c.Locations)
            {
                if (loc == c.CareerLoc) continue;
                loc.CheckWorkers();
                foreach (SimDescription w in loc.Workers) if (!w.CareerManager.IsBoss && !w.CareerManager.IsCoworker && w.Household != own) set.Add(w, true);
            }
            if (FarDescSitesCareer.ChooseBossFromSet(c, set)) return;
            if (c.Coworkers.Count > 0)
            {
                SimDescription cw = RandomUtil.GetRandomObjectFromList(c.Coworkers);
                c.RemoveCoworker(cw);
                c.SetBoss(cw);
                FarDescSitesCareer.AddCoworkerVirtual(c);
                return;
            }
            Predicate<Household> walk = delegate(Household h) { return !h.IsSpecialHousehold && h != own; };
            Predicate<SimDescription> free = delegate(SimDescription d) { return (d.Adult || d.Elder) && d.CareerManager.Occupation == null; };
            int lf = FarDesc.LoadFailures;
            SimDescription pick = FarDesc.Pick(FarDescSitesCareer.Key("Career.ChooseBoss"), FarDescSitesCareer.Walk(walk, free), FarDescRulesCareer.AdultElderFree(), delegate(SimDescription d) {
                if (!FarDescSitesCareer.HumanOf(d) || !walk(d.Household) || !free(d)) return false;
                return d.AcquireOccupation(new AcquireOccupationParameters(c.CareerLoc, false, true));
            });
            if (pick != null) { c.SetBoss(pick); return; }
            if (FarDescSitesCareer.LostLoad(lf)) return;  // no boss this time; EA asks again later
            Household made = FarDescSitesCareer.CreateFallbackHousehold(true);
            if (made != null) FarDescSitesCareer.ChooseBossFromSet(c, FarDescSitesCareer.Set(FarDescSitesCareer.YoungAdultUp(made)));
        }
        public void ChooseBossOrig() { }

        // ---- Occupation.AddCoworker() (base; Career and LawEnforcement call it last): a young adult or older with no
        // occupation from every household but special ones and the owner's, drawn until one the career considers takes
        // the job; else a created household's young adults ----
        public bool AddCoworkerHook()
        {
            if (!FarDescSitesCareer.Active()) return AddCoworkerOrig();
            bool side = false;
            try { return AddCoworkerStored(ref side); }
            catch (Exception e) { FarDescSitesCareer.SiteError("Occupation.AddCoworker", e); return side ? false : AddCoworkerOrig(); }
        }

        bool AddCoworkerStored(ref bool side)
        {
            FarDesc.Count("mhSiteCareer");
            Occupation o = (Occupation)(object)this;
            Household own = o.OwnerDescription.Household;
            Predicate<Household> walk = delegate(Household h) { return !h.IsSpecialHousehold && h != own; };
            Predicate<SimDescription> free = delegate(SimDescription d) { return d.YoungAdultOrAbove && d.CareerManager.Occupation == null; };
            int lf = FarDesc.LoadFailures; bool sideFlag = false;
            SimDescription pick = null;
            try { pick = FarDesc.Pick(FarDescSitesCareer.Key("Occupation.AddCoworker"), FarDescSitesCareer.Walk(walk, free), FarDescRulesCareer.YoungAdultUpFree(), delegate(SimDescription d) {
                if (!FarDescSitesCareer.HumanOf(d) || !walk(d.Household) || !free(d) || !FarDescSitesCareer.Consider(o, d)) return false;
                sideFlag = true;
                return d.AcquireOccupation(FarDescSitesCareer.CoworkerParams(o));
            }); }
            finally { side |= sideFlag; }
            if (pick != null) { o.AddCoworker(pick); return true; }
            if (FarDescSitesCareer.LostLoad(lf)) return false;  // none added this time
            side = true;
            Household made = FarDescSitesCareer.CreateFallbackHousehold(false);
            return made != null && FarDescSitesCareer.ChooseCoworkerFromSet(o, FarDescSitesCareer.Set(FarDescSitesCareer.YoungAdultUp(made)));
        }
        public bool AddCoworkerOrig() { return false; }

        // ---- AddSim / AddServoBot factories (`this` is the private Factory) ----
        public StoryAction AddSimFactoryHook(StoryProgressionService.StoryActionCreationParams p, ActionTuning tuning)
        {
            if (!FarDescSitesCareer.Active()) return AddSimFactoryOrig(p, tuning);
            List<Household> res = new List<Household>();
            foreach (Household h in Household.sHouseholdList) if (FarDescSitesCareer.ActionHousehold(h)) res.Add(h);
            StoryAction a = AddSimFactoryOrig(p, tuning);  // EA's constructor: its own uniform pick over res
            if (a == null) return null;
            try
            {
                Household win = StoredWin("AddSim.AddSim", res, delegate(Household h) { return FarDescSitesCareer.ActionHousehold(h); });
                if (win != null) FarDescSitesCareer.AddSimFor(a, win, p.ActionKey == "Have Baby");
            }
            catch (Exception e) { FarDescSitesCareer.SiteError("AddSim.AddSim", e); }  // EA's constructed action stands
            return a;
        }
        public StoryAction AddSimFactoryOrig(StoryProgressionService.StoryActionCreationParams p, ActionTuning tuning) { return null; }

        public StoryAction AddServoBotFactoryHook(StoryProgressionService.StoryActionCreationParams p, ActionTuning tuning)
        {
            if (!FarDescSitesCareer.Active()) return AddServoBotFactoryOrig(p, tuning);
            List<Household> res = new List<Household>();
            foreach (Household h in Household.sHouseholdList)
            {
                if (!FarDescSitesCareer.ActionHousehold(h)) continue;
                if (h.LotHome == null) { res.Add(h); continue; }
                Lot.LotMetrics m = new Lot.LotMetrics();
                h.LotHome.GetLotMetrics(ref m);
                if (m.HasBotBed) res.Add(h);
            }
            StoryAction a = AddServoBotFactoryOrig(p, tuning);
            if (a == null) return null;
            // a stored household has no home lot: EA takes it without the bot-bed test
            try
            {
                Household win = StoredWin("AddServoBot.AddServoBot", res, delegate(Household h) { return FarDescSitesCareer.ActionHousehold(h) && h.LotHome == null; });
                if (win != null) FarDescSitesCareer.AddServoBotFor(a, win);
            }
            catch (Exception e) { FarDescSitesCareer.SiteError("AddServoBot.AddServoBot", e); }  // EA's constructed action stands
            return a;
        }
        public StoryAction AddServoBotFactoryOrig(StoryProgressionService.StoryActionCreationParams p, ActionTuning tuning) { return null; }

        // One draw over the constructor's resident pool plus every stored household: null when a resident wins (the
        // constructor's own pick stands) or nothing qualifies, else the loaded stored household that won.
        static Household StoredWin(string site, List<Household> res, Predicate<Household> storedRule)
        {
            FarDesc.Count("mhSiteCareer");
            Household w = FarDesc.PickHousehold(site, res, delegate(Household h) { return res.Contains(h) || storedRule(h); });
            return w != null && !res.Contains(w) ? w : null;
        }
    }
}
