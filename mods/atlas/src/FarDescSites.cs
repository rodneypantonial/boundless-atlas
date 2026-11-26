// Class (b) pick sites of the far description store (docs/045 §3.4, MH-6; table docs/data/mh1-enumerators.csv).
// Each swapped body takes EA's own path while nothing is stored (same answer, same random draws). With stored Sims it
// builds EA's resident pool by the site's rules, written here from the behaviour (never copied), and draws over that
// pool plus every stored Sim or household the site's facet filter lets through (a superset: the filter never refuses
// one EA's rules would take). Every drawn candidate is decided by the site's rules; a stored one is loaded back first,
// so only drawn candidates load. FarDescCore.Pick gives EA's odds (uniform over the accepted pool, offline self-test).
// First-match sites keep EA's order: resident households in list order, then stored Sims in store order (a loaded
// group is appended to the household list, so that is the order EA itself would walk after the load).
// No hook yields. Sites not in this file are not hooked yet: [FarDesc] Enable=1 stands down until all 64 are.
using System;
using System.Collections.Generic;
using System.Reflection;
using Sims3.Gameplay;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.StoryProgression;
using Sims3.UI.Hud;

namespace Atlas
{
    static class FarDescSites
    {
        const BindingFlags kInst = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;

        internal static void Apply()
        {
            Type sa = typeof(StoryAction), cp = typeof(StoryProgressionService.StoryActionCreationParams);
            Type sdPred = sa.GetNestedType("SimDescriptionPredicate", BindingFlags.NonPublic | BindingFlags.Public);
            Type hhPred = sa.GetNestedType("HouseholdPredicate", BindingFlags.NonPublic | BindingFlags.Public);
            if (sdPred == null || hhPred == null) { FarDesc.Say("atlas:fd ERROR step site: StoryAction predicate types not found"); return; }
            FarDesc.Site("StoryAction.SelectRandomSimDescription", sa, "SelectRandomSimDescription", new Type[] { sdPred, cp, typeof(bool) }, typeof(FdStoryActionHook), "SelectSimHook", "SelectSimOrig");
            FarDesc.Site("StoryAction.SelectRandomHousehold", sa, "SelectRandomHousehold", new Type[] { hhPred, cp }, typeof(FdStoryActionHook), "SelectHouseholdHook", "SelectHouseholdOrig");
            FarDesc.Site("StoryAction.FindOccultSimDescription", sa, "FindOccultSimDescription", new Type[] { sdPred, cp, typeof(OccultTypes) }, typeof(FdStoryActionHook), "FindOccultHook", "FindOccultOrig");
        }

        // StoryAction's private rules, asked through reflection on the action itself
        static MethodInfo mProtSim, mProtHh, mBucketSim, mBucketHh;
        static void Bind()
        {
            if (mProtSim != null) return;
            Type sa = typeof(StoryAction), cp = typeof(StoryProgressionService.StoryActionCreationParams);
            mProtSim = sa.GetMethod("IsFullProtected", kInst, null, new Type[] { typeof(SimDescription) }, null);
            mProtHh = sa.GetMethod("IsFullProtected", kInst, null, new Type[] { typeof(Household) }, null);
            mBucketSim = sa.GetMethod("IsInBucket", kInst, null, new Type[] { typeof(SimDescription), cp }, null);
            mBucketHh = sa.GetMethod("IsInBucket", kInst, null, new Type[] { typeof(Household), cp }, null);
        }

        // a household StoryAction's walks skip: special, the active one, the travel household
        internal static bool SkipHousehold(Household h) { return h == null || h.IsSpecialHousehold || h.IsActive || h == GameStates.TravelHousehold; }

        internal static bool SimRule(object action, Delegate pred, StoryProgressionService.StoryActionCreationParams p, SimDescription d)
        {
            Bind();
            if ((bool)mProtSim.Invoke(action, new object[] { d })) return false;
            if (pred != null && !(bool)pred.DynamicInvoke(new object[] { d })) return false;
            return p.ForcedBucketNumber == -1 || (bool)mBucketSim.Invoke(action, new object[] { d, p });
        }

        internal static bool HouseholdRule(object action, Delegate pred, StoryProgressionService.StoryActionCreationParams p, Household h)
        {
            Bind();
            if (SkipHousehold(h) || (bool)mProtHh.Invoke(action, new object[] { h })) return false;
            if (p.ForcedBucketNumber != -1 && !(bool)mBucketHh.Invoke(action, new object[] { h, p })) return false;
            return pred == null || (bool)pred.DynamicInvoke(new object[] { h });
        }

        // the members a StoryAction walk sees: humans (SimDescriptions) or everyone (AllSimDescriptions)
        internal static List<SimDescription> Members(Household h, bool all) { return all ? h.AllSimDescriptions : h.SimDescriptions; }

        internal static FarDescCore.FacetFilter Humans(bool all)
        {
            FarDescCore.FacetFilter f = new FarDescCore.FacetFilter();
            if (!all) f.SpeciesIs = 0x100;  // SimDescriptions holds the human members [inferred from Household.Members' split lists]
            return f;
        }
    }

    // Swapped bodies on StoryAction (instance: `this` is the StoryAction). Delegates are typed Delegate: the game's
    // predicate types are protected; the stack shape is the same.
    public class FdStoryActionHook
    {
        public SimDescription SelectSimHook(Delegate predicate, StoryProgressionService.StoryActionCreationParams p, bool useAll)
        {
            if (!FarDesc.FarActive) return SelectSimOrig(predicate, p, useAll);
            object self = this;
            List<SimDescription> pool = new List<SimDescription>();
            foreach (Household h in Household.sHouseholdList) if (!FarDescSites.SkipHousehold(h)) pool.AddRange(FarDescSites.Members(h, useAll));
            int site = Array.IndexOf(FarDesc.kPickSites, "StoryAction.SelectRandomSimDescription");
            return FarDesc.Pick(site, pool, FarDescSites.Humans(useAll), delegate(SimDescription d) {
                return d.Household != null && !FarDescSites.SkipHousehold(d.Household) && (useAll || d.Household.SimDescriptions.Contains(d))
                    && FarDescSites.SimRule(self, predicate, p, d);
            });
        }
        public SimDescription SelectSimOrig(Delegate predicate, StoryProgressionService.StoryActionCreationParams p, bool useAll) { return null; }

        public Household SelectHouseholdHook(Delegate predicate, StoryProgressionService.StoryActionCreationParams p)
        {
            if (!FarDesc.FarActive) return SelectHouseholdOrig(predicate, p);
            object self = this;
            List<Household> pool = new List<Household>();
            foreach (Household h in Household.sHouseholdList) if (h != null) pool.Add(h);
            return FarDesc.PickHousehold("StoryAction.SelectRandomHousehold", pool, delegate(Household h) { return FarDescSites.HouseholdRule(self, predicate, p, h); });
        }
        public Household SelectHouseholdOrig(Delegate predicate, StoryProgressionService.StoryActionCreationParams p) { return null; }

        // EA: the first Sim, in walk order, that passes the rules and has the occult type
        public SimDescription FindOccultHook(Delegate predicate, StoryProgressionService.StoryActionCreationParams p, OccultTypes occult)
        {
            if (!FarDesc.FarActive) return FindOccultOrig(predicate, p, occult);
            object self = this;
            Predicate<SimDescription> ok = delegate(SimDescription d) {
                return d.OccultManager != null && d.OccultManager.HasOccultType(occult) && FarDescSites.SimRule(self, predicate, p, d);
            };
            List<SimDescription> pool = new List<SimDescription>();
            foreach (Household h in Household.sHouseholdList) if (!FarDescSites.SkipHousehold(h)) pool.AddRange(h.SimDescriptions);
            foreach (SimDescription d in pool) if (ok(d)) return d;
            FarDescCore.FacetFilter f = FarDescSites.Humans(false);
            f.OccultAny = (uint)occult;
            foreach (ulong id in FarDesc.FarMatching(f))
            {
                SimDescription d = FarDesc.LoadFar(id);
                if (d != null && d.Household != null && !FarDescSites.SkipHousehold(d.Household) && ok(d)) return d;
            }
            return null;
        }
        public SimDescription FindOccultOrig(Delegate predicate, StoryProgressionService.StoryActionCreationParams p, OccultTypes occult) { return null; }
    }
}
