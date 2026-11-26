// Class (b) pick sites of the far description store (docs/045 §3.4, MH-6; table docs/data/mh1-enumerators.csv).
// Each swapped body takes EA's own path while nothing is stored (same answer, same random draws). With stored Sims it
// builds EA's resident pool by the site's rules, written here from the behaviour (never copied), and draws over that
// pool plus every stored Sim or household the site's facet filter lets through (a superset: the filter never refuses
// one EA's rules would take). Every drawn candidate is decided by the site's rules; a stored one is loaded back first,
// so only drawn candidates load. FarDescCore.Pick gives EA's odds (uniform over the accepted pool, offline self-test).
// First-match sites keep EA's order: resident households in list order, then stored Sims in store order (a loaded
// group is appended to the household list, so that is the order EA itself would walk after the load).
// kProven lists the sites whose pool rule keeps every stored Sim out (no swap needed). No hook yields. Sites in neither
// list are not covered yet: [FarDesc] Enable=1 stands down until all 64 are.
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

        // Sites whose pool can never hold a stored Sim, with the rule that keeps it out. A stored Sim has no home lot,
        // no Sim object, no role, no property, is in no special household, and its group has no relationship,
        // genealogy, coworker or boss edge to a resident Sim (FarDesc.Compute pins all of those). EA's rule read in the
        // decompile [inferred per site; docs/045 §8 table]. Changing any of those pin rules reopens these sites.
        // Fingerprint of the pin rules every covered site relies on (regions marked "pin-rules" in FarDesc.cs and
        // FarDescCore.cs: Special, HasInventory, Compute, the Evict re-check, Graph.Compute). The offline self-test
        // (tools/selftest/fardesc/run.ts) fails when they change: re-review kProven and the swapped sites (townie pools:
        // a stored Sim's household has no home lot and is not special, so it is a townie household), then update this.
        internal const string kPinRulesHash = "0a9341d3b973fa1c:4";

        internal static readonly string[][] kProven = {
            new string[] { "Athletic.FindSoccerOpponentAndSetSkill", "TournamentManagement.GetWeightedOpponents: Sim objects only" },
            new string[] { "LogicSkill.FindSuitableChessRankOpponent", "TournamentManagement.GetWeightedOpponents: Sim objects only" },
            new string[] { "MartialArts.FindSparTournamentOpponent", "TournamentManagement.GetWeightedOpponents: Sim objects only" },
            new string[] { "PropertyData.PrivateLot.Dispose", "other households that own property on the lot: owners stay resident" },
            new string[] { "TrickOrTreatSituation.SendNPCTrickOrTreaters", "Sim objects at home of households in the world" },
            new string[] { "AddRoommate.AddRoommate", "households with a home lot" },
            new string[] { "KillRoommate.SelectTarget", "households with a home lot" },
            new string[] { "RemoveRoommate.SelectTarget", "households with a home lot" },
            new string[] { "FireFightingJob.FindSimToTrap", "Sims with a Sim object" },
            new string[] { "PerformanceCareer.OnLevelUp", "Sims with an active proprietor role" },
            new string[] { "NpcParty.GetCandidateHosts", "every caller drops hosts without a home lot or Sim object (RemoveInvalidHosts) before any draw; known hosts come from the active household's relationships" },
            new string[] { "NpcParty.ScheduleUniversityWelcomeParty", "RemoveInvalidHosts before the shuffle" },
            new string[] { "PrivateEyeInteractions.Stakeout.InitiateCrimeToWitness", "living-in-world households (home lot), Sim objects" },
            new string[] { "LunarCycleManager.TriggerLunarEvents", "living-in-world households (home lot), Sim objects" },
            new string[] { "ImprovedProtestSituation.ScheduleTodaysprotest", "living-in-world households (home lot), Sim objects" },
            new string[] { "NpcParty.GetRandomNpcCelebrityGuest", "living-in-world households (home lot)" },
            new string[] { "SocialComponent.FindSimsOfRelationshipType", "coworkers, role givers and actors on lots: Sim objects or coworker edges" },
            new string[] { "OnlineDatingManager.OnlineDatingRecord.PopulateMatches", "living-in-world households (home lot)" },
            new string[] { "SmartphoneModel.UpdateSimsToShow", "living-in-world households (home lot)" },
            new string[] { "SpellBook.CastSpell.SpellSummon", "urnstones with Sim objects, living-in-world households (home lot)" },
            new string[] { "Occupation.TryGetCandidateResidentialLots", "living-in-world households (home lot)" },
            new string[] { "PetAdoption.CreatePetInNeighbor", "living-in-world households (home lot)" },
            new string[] { "AddHorse.AddHorse", "living-in-world households (home lot)" },
            new string[] { "AddPet.AddPet", "living-in-world households (home lot)" },
            new string[] { "Demographics.PetPopulationDemographic.Value", "counts living-in-world households (home lot)" },
            new string[] { "NpcBonfireParty.StartNpcBonfireParty", "hosts: RemoveInvalidHosts; guests: the host's relationships" },
            new string[] { "NpcCostumeParty.StartNpcCostumeParty", "hosts: RemoveInvalidHosts; guests: the host's relationships" },
            new string[] { "NpcFeastParty.StartNpcFeastParty", "hosts: RemoveInvalidHosts; guests: the host's relationships" },
            new string[] { "NpcHouseParty.StartNpcHouseParty", "hosts: RemoveInvalidHosts; guests: the host's relationships" },
            new string[] { "NpcJuiceKeggerParty.StartNpcJuiceKeggerParty", "hosts: RemoveInvalidHosts; guests: the host's relationships" },
            new string[] { "NpcParty.StartNpcParty", "hosts: RemoveInvalidHosts; guests: the host's relationships" },
            new string[] { "NpcPoolParty.StartNpcPoolParty", "hosts: RemoveInvalidHosts; guests: the host's relationships" },
            new string[] { "NpcMasqueradeBallParty.StartNpcMasqueradeBallParty", "hosts: RemoveInvalidHosts; guests: the host's relationships" },
            new string[] { "NpcTailgatingParty.StartNpcTailgatingParty", "hosts: RemoveInvalidHosts; guests: the host's relationships" },
            new string[] { "NpcVictoryParty.StartNpcVictoryParty", "hosts: RemoveInvalidHosts; guests: the host's relationships" },
        };

        internal static void Apply()
        {
            foreach (string[] pr in kProven) FarDesc.Proven(pr[0]);
            FarDescSitesTownie.Apply(); FarDescSitesCareer.Apply(); FarDescSitesDemo.Apply();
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
