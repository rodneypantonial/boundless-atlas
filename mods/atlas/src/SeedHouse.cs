// Generated households as EA objects, phases P3 and P4 (sims-3-modernization docs/361 §1.3, §6.4 C1-C5, §6.5 C6;
// Atlas docs/048 §3, §4): create a household from G on an empty slot (transient), keep it while a viewer is near, and at
// go-far either evict it (back to virtual: it is G again) or promote it (EA's for good) by the evict test of SeedRules.
//
// Create (C1, C2, C4): every member from a pool outfit (new SimOutfit(key), no CAS), the id of G (bit 0 set) after our
// own uniqueness test and MakeUniqueId (keeps a set unique id), names, traits, zodiac and occupation from the spec,
// AddSilent + OnHouseholdChanged (no LearnInfo draws), relationships with checkForAttraction false, the family tree
// inside the household, MoveIn on the slot. The allergy draw is left forgettable (C2). The household's telemetry id
// draw is overwritten from G.
// Evict (C3, C5, C6): mini record (L1), genealogy (L2), outfits (L3), then EA's own emigration sequence (move out,
// destroy Sim objects, remove and dispose each description, no mini record added). The household's dispose runs one
// script tick later (C6): it is pending until it has left Household.sHouseholdList, and the save gate refuses a normal
// save while one is pending. Weak references to everything evicted are counted after a full collection (C5, harness).
// Promote: stop tracking. Nothing else: a promoted household is EA's, recognised as such by every later load because a
// lot with an EA household is never a slot.
//
// Household rule: a transient household with any member that is household, selected or of unknown scope (no active
// household) is promoted, never evicted, and stays EA's; the shadow lot is never the household's (SlotAction).
// Session-only state: nothing here is saved; at quit every list is dropped.
using System;
using System.Collections.Generic;
using System.Reflection;
using Sims3.Gameplay;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.ActorSystems;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Careers;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Socializing;
using Sims3.Gameplay.Utilities;
using Sims3.SimIFace;
using Sims3.SimIFace.CAS;

namespace Atlas
{
    public static class SeedHouse
    {
        public sealed class Live
        {
            public Household H;
            public SeedCore.Household Spec;   // what was created
            public ulong Lot, Seed;
            public int Pg;
            public bool EverHousehold;
        }

        static readonly Dictionary<ulong, Live> sLive = new Dictionary<ulong, Live>();   // household id -> transient
        static readonly List<Household> sPending = new List<Household>();                 // evicted, dispose not yet run
        static readonly List<WeakReference> sGone = new List<WeakReference>();            // evicted descriptions and households
        static readonly Dictionary<string, int> sPromoted = new Dictionary<string, int>();
        static int cCreated, cCreateFail, cIdClash, cEvicted, cTraitMiss, cCareerMiss, cPasses, cSaveOutside, cRelStripped, cGateRefused, cSavePromoted, cEvictLeft = -1;

        public static int LiveCount { get { return sLive.Count; } }
        public static bool IsTransient(Household h) { return h != null && sLive.ContainsKey(h.HouseholdId); }

        // ---- create ----

        // null = created (h set), else why not (nothing left behind)
        public static string Create(SeedCore.Household spec, ulong seed, Lot lot, bool live, out Household h)
        {
            h = null;
            if (!SeedLooks.Ready) return "no looks pool (" + SeedLooks.Status() + ")";
            if (lot == null || lot.Household != null) return "lot taken";
            if (spec.Members.Count == 0) return "no members";
            List<SimOutfit> every = new List<SimOutfit>();
            foreach (SeedCore.Member m in spec.Members)
            {
                SimOutfit o = SeedLooks.Outfit(m, 0);
                if (o == null) return "looks missing b" + SeedRules.Bucket(m.Stage, m.Gender);
                every.Add(o);
            }
            Household x = null;
            List<SimDescription> made = new List<SimDescription>();
            try
            {
                x = Household.Create();
                x.mHouseholdTelemetryId = (uint)SeedCore.M(seed ^ spec.LotId ^ spec.Gen);
                x.SetName(SeedCore.kLast[spec.Last]);
                x.ModifyFamilyFunds(spec.Funds - x.FamilyFunds);
                for (int i = 0; i < spec.Members.Count; i++)
                {
                    SeedCore.Member m = spec.Members[i];
                    SimDescription d = new SimDescription(every[i]);
                    made.Add(d);
                    // C4: our own test before the setter (MakeUniqueId would replace a duplicate silently)
                    if (!d.IsSimDescriptionIdUnique(m.Id)) { cIdClash++; throw new InvalidOperationException("id clash " + SeedCore.Hex16(m.Id)); }
                    d.SimDescriptionId = m.Id;
                    if (d.MakeUniqueId() != m.Id) { cIdClash++; throw new InvalidOperationException("id replaced " + SeedCore.Hex16(m.Id)); }
                    d.FirstName = SeedRules.FirstName(m);
                    d.LastName = SeedCore.kLast[spec.Last];
                    d.Zodiac = (Zodiac)(uint)((m.Id >> 8) % 12);
                    for (int c = 1; c < SeedRules.kCats.Length; c++) { SimOutfit o = SeedLooks.Outfit(m, c); if (o != null) d.AddOutfit(o, SeedLooks.Category(c)); }
                    foreach (int t in m.Traits)
                    {
                        TraitNames tn;
                        if (TryEnum(SeedCore.kTraits[t], out tn) && d.TraitManager.AddElement(tn)) continue;
                        cTraitMiss++;
                    }
                    x.AddSilent(d);
                    d.OnHouseholdChanged(x, false);
                }
                Family(spec, made);
                for (int i = 0; i < spec.Members.Count; i++)
                {
                    SeedCore.Member m = spec.Members[i];
                    if (m.Career == 0) continue;
                    OccupationNames on;
                    bool ok = false;
                    try { ok = TryEnum(SeedCore.kCareers[m.Career], out on) && made[i].CareerManager != null && made[i].CareerManager.AcquireOccupation(new AcquireOccupationParameters(on, false, false)); }
                    catch (Exception) { ok = false; }
                    if (!ok) cCareerMiss++;
                }
                lot.MoveIn(x);
                if (live) foreach (SimDescription d in made) d.Instantiate(lot);
                Live l = new Live(); l.H = x; l.Spec = spec; l.Lot = lot.LotId; l.Seed = seed; l.Pg = spec.Pg;
                sLive[x.HouseholdId] = l;
                cCreated++;
                h = x;
                return null;
            }
            catch (Exception e)
            {
                cCreateFail++;
                if (x != null) Remove(x, made);
                return "create " + e.GetType().Name + " " + e.Message;
            }
        }

        static bool TryEnum<T>(string name, out T v)
        {
            v = default(T);
            try { v = (T)Enum.Parse(typeof(T), name); return true; } catch (Exception) { return false; }
        }

        // relationships between every pair (no attraction draw) and the tree inside the household (docs/361 §1.2)
        static void Family(SeedCore.Household spec, List<SimDescription> d)
        {
            int head = -1, spouse = -1, parent = -1;
            for (int i = 0; i < spec.Members.Count; i++)
            {
                int r = spec.Members[i].Rel;
                if (r == SeedCore.kRelHead) head = i; else if (r == SeedCore.kRelSpouse) spouse = i; else if (r == SeedCore.kRelParent) parent = i;
            }
            for (int i = 0; i < d.Count; i++) for (int j = i + 1; j < d.Count; j++) Relationship.Get(d[i], d[j], true, false);
            if (head >= 0 && spouse >= 0) d[head].Genealogy.Marry(d[spouse].Genealogy);
            for (int i = 0; i < spec.Members.Count; i++)
            {
                if (spec.Members[i].Rel != SeedCore.kRelChild) continue;
                if (head >= 0) d[head].Genealogy.AddChild(d[i].Genealogy);
                if (spouse >= 0) d[spouse].Genealogy.AddChild(d[i].Genealogy);
                for (int j = i + 1; j < spec.Members.Count; j++) if (spec.Members[j].Rel == SeedCore.kRelChild) d[i].Genealogy.AddSibling(d[j].Genealogy);
            }
            if (parent >= 0 && head >= 0) d[parent].Genealogy.AddChild(d[head].Genealogy);
        }

        // ---- the evict test facts ----

        static bool HouseholdScope(SimDescription d, Household act)
        {
            if (act == null || d == null) return true;
            return d.Household == act;
        }

        static readonly FieldInfo sMiniField = typeof(MiniSimDescription).GetField("sMiniSims", BindingFlags.Static | BindingFlags.NonPublic);

        public static SeedRules.Facts Facts(Live l)
        {
            SeedRules.Facts f = new SeedRules.Facts();
            Household act = Household.ActiveHousehold;
            f.Unknown = act == null || l.H == null || l.H.HasBeenDestroyed;
            if (f.Unknown) return f;
            Dictionary<SimDescription, bool> mine = new Dictionary<SimDescription, bool>();
            foreach (SimDescription d in l.H.AllSimDescriptions) mine[d] = true;
            List<string> lines = new List<string>();
            foreach (SimDescription d in l.H.AllSimDescriptions)
            {
                if (HouseholdScope(d, act)) f.Household = true;
                Sim s = d.CreatedSim;
                if (s != null && (s == PlumbBob.SelectedActor || s.IsSelectable)) f.Selected = true;
                if (d.Partner != null && !mine.ContainsKey(d.Partner)) f.OutsideRelations++;
                if (d.AssignedRole != null || d.OccupationAsAcademicCareer != null) f.InboundRefs++;
                if (d.IsGhost || (d.OccultManager != null && d.OccultManager.HasAnyOccultType())) f.Occult = true;
                if (d.IsPregnant) f.Pregnant = true;
                lines.Add(Line(d));
            }
            if (f.Household) l.EverHousehold = true;
            f.EverHousehold = l.EverHousehold;
            // both directions of the global table: a pair with a Sim outside the household that is not transient
            foreach (KeyValuePair<SimDescription, Dictionary<SimDescription, Relationship>> a in Relationship.sAllRelationships)
            {
                bool aMine = mine.ContainsKey(a.Key);
                foreach (SimDescription b in a.Value.Keys)
                {
                    bool bMine = mine.ContainsKey(b);
                    if (aMine == bMine) continue;
                    SimDescription other = aMine ? b : a.Key;
                    if (other == null || !IsTransient(other.Household)) f.OutsideRelations++;
                }
            }
            Dictionary<ulong, MiniSimDescription> mini = sMiniField != null ? sMiniField.GetValue(null) as Dictionary<ulong, MiniSimDescription> : null;
            if (sMiniField == null) f.Unknown = true;  // cannot see L1: keep
            else if (mini != null)
                foreach (SimDescription d in l.H.AllSimDescriptions)
                {
                    MiniSimDescription m;
                    if (mini.TryGetValue(d.SimDescriptionId, out m) && m != null && m.ProtectionFlags != MiniSimDescription.ProtectionFlag.None) f.MiniProtected = true;
                }
            f.Funds = l.H.FamilyFunds;
            lines.Sort(StringComparer.Ordinal);
            f.Observed = lines;
            return f;
        }

        static string Stage(CASAgeGenderFlags a)
        {
            switch (a & CASAgeGenderFlags.AgeMask)
            {
                case CASAgeGenderFlags.Baby: return "Baby";
                case CASAgeGenderFlags.Toddler: return "Toddler";
                case CASAgeGenderFlags.Child: return "Child";
                case CASAgeGenderFlags.Teen: return "Teen";
                case CASAgeGenderFlags.YoungAdult: return "YoungAdult";
                case CASAgeGenderFlags.Adult: return "Adult";
                case CASAgeGenderFlags.Elder: return "Elder";
                default: return "?";
            }
        }

        static string Line(SimDescription d)
        {
            List<string> t = new List<string>();
            foreach (Trait x in d.TraitManager.List) if (!x.IsHidden) t.Add(x.Guid.ToString());
            string career = d.Occupation != null ? ((OccupationNames)d.Occupation.Guid).ToString() : "None";
            return SeedRules.MemberLine(d.SimDescriptionId, d.FirstName, d.LastName, Stage(d.Age), d.IsFemale, t, career);
        }

        // ---- go-far pass (hourly, live mode only): evict or promote every far transient household ----

        public static void Pass(float band)
        {
            if (sLive.Count == 0 && sPending.Count == 0) return;
            cPasses++;
            Drain();
            Household act = Household.ActiveHousehold;
            Vector3 cam = Vector3.Invalid;
            try { cam = CameraController.GetTarget(); } catch (Exception) { }
            foreach (Live l in new List<Live>(sLive.Values))
            {
                if (l.H == null || l.H.HasBeenDestroyed) { sLive.Remove(Key(l)); continue; }
                float nh = Nearest(l, act), nc = cam == Vector3.Invalid ? -1f : NearestTo(l, cam);
                if (!SeedRules.IsFar(nh, nc, band)) continue;
                SeedRules.Facts f = Facts(l);
                long now = SimClock.CurrentTicks;
                string why = SeedRules.Verdict(f, l.Spec);
                if (why == "durable" || why == "members") { string w2 = SeedRules.Verdict(f, SeedCore.Generate(l.Seed, l.Lot, now, l.Pg)); if (w2 == null) why = null; }
                if (why == null) Evict(l); else Promote(l, why);
            }
        }

        static ulong Key(Live l) { foreach (KeyValuePair<ulong, Live> p in sLive) if (p.Value == l) return p.Key; return 0; }

        // distance from the household's members (Sim object, else the lot) to the nearest household Sim; -1 unknown
        static float Nearest(Live l, Household act)
        {
            if (act == null) return -1f;
            float best = float.MaxValue;
            foreach (Sim s in act.AllActors) { if (s == null) return -1f; float d = NearestTo(l, s.Position); if (d < 0) return -1f; if (d < best) best = d; }
            return best == float.MaxValue ? -1f : best;
        }

        static float NearestTo(Live l, Vector3 p)
        {
            float best = float.MaxValue;
            Lot lot = LotManager.GetLot(l.Lot);
            foreach (SimDescription d in l.H.AllSimDescriptions)
            {
                Vector3 q = d.CreatedSim != null ? d.CreatedSim.Position : (lot != null ? lot.Position : Vector3.Invalid);
                if (q == Vector3.Invalid) return -1f;
                float dx = q.x - p.x, dz = q.z - p.z, dd = (float)Math.Sqrt(dx * dx + dz * dz);
                if (dd < best) best = dd;
            }
            return best == float.MaxValue ? -1f : best;
        }

        public static void Promote(Live l, string why)
        {
            sLive.Remove(l.H.HouseholdId);
            int n; sPromoted.TryGetValue(why, out n); sPromoted[why] = n + 1;
            SeedSims.Say("atlas:seed promote lot=" + l.Lot + " household=" + l.H.HouseholdId + " why=" + why);
        }

        // C3 + EA's emigration sequence; the household's dispose follows one script tick later (C6)
        public static void Evict(Live l)
        {
            sLive.Remove(l.H.HouseholdId);
            List<SimDescription> ds = new List<SimDescription>(l.H.AllSimDescriptions);
            Remove(l.H, ds);
            cEvicted++;
            SeedSims.Say("atlas:seed evict lot=" + l.Lot + " members=" + ds.Count);
        }

        static void Remove(Household h, List<SimDescription> ds)
        {
            foreach (SimDescription d in ds)
            {
                try { if (MiniSimDescription.Find(d.SimDescriptionId) != null) MiniSimDescription.RemoveMSD(d.SimDescriptionId); } catch (Exception) { }
                try { if (d.Genealogy != null) d.Genealogy.ClearAllGenealogyInformation(); } catch (Exception) { }
                try { d.ClearOutfits(true); } catch (Exception) { }
            }
            try { if (h.LotHome != null) h.MoveOut(); } catch (Exception) { }
            foreach (Sim s in new List<Sim>(h.AllActors)) try { s.Destroy(); } catch (Exception) { }
            foreach (SimDescription d in ds)
            {
                try { if (h.Contains(d)) h.Remove(d); } catch (Exception) { }
                try { d.Dispose(true, false, false); } catch (Exception) { }
                sGone.Add(new WeakReference(d));
            }
            if (!h.HasBeenDestroyed) try { h.Destroy(); } catch (Exception) { }
            sGone.Add(new WeakReference(h));
            sPending.Add(h);
        }

        // households whose deferred dispose has run leave the pending list
        static void Drain()
        {
            for (int i = sPending.Count - 1; i >= 0; i--) if (!Household.sHouseholdList.Contains(sPending[i])) sPending.RemoveAt(i);
        }

        public static int Pending() { Drain(); return sPending.Count; }

        // harness only (a full collection): evicted objects still alive (C5, seedEvictLeft; must be 0)
        public static int LeakCheck()
        {
            Drain();
            GC.Collect(); GC.WaitForPendingFinalizers(); GC.Collect();
            int n = 0;
            foreach (WeakReference w in sGone) if (w.IsAlive) n++;
            cEvictLeft = n;
            return n;
        }

        // ---- P4: save gate and pre-save audit ----

        // household Sims standing outside the loaded world (N1); placed Sims only. [inferred bound: 0 .. 8192 m]
        public static int SimsOutsideWorld()
        {
            int n = 0;
            Household act = Household.ActiveHousehold;
            if (act == null) return 0;
            foreach (Sim s in act.AllActors)
            {
                if (s == null || !s.InWorld) continue;
                Vector3 p = s.Position;
                if (float.IsNaN(p.x) || float.IsNaN(p.z) || p.x < -1f || p.z < -1f || p.x > 8193f || p.z > 8193f) n++;
            }
            if (n > 0) cSaveOutside++;
            return n;
        }

        public static uint Gate(bool travel)
        {
            string why;
            uint rc = SeedRules.Gate(travel, Pending(), SimsOutsideWorld(), out why);
            if (why != null) { cGateRefused += rc != 0 ? 1 : 0; SeedSims.Say("atlas:seed save gate " + (travel ? "travel-unrefusable" : "refused") + " " + why); }
            return rc;
        }

        // before EA's body: every transient household still listed is promoted (it is in this save, so EA's), and no
        // relationship may name a generated id that is not in the save (N2: by construction none; strip is the last resort)
        public static void PreSave()
        {
            foreach (Live l in new List<Live>(sLive.Values)) { cSavePromoted++; Promote(l, "save"); }
            Dictionary<ulong, bool> saved = new Dictionary<ulong, bool>();
            foreach (Household h in Household.sHouseholdList) foreach (SimDescription d in h.AllSimDescriptions) saved[d.SimDescriptionId] = true;
            List<Relationship> strip = new List<Relationship>();
            foreach (KeyValuePair<SimDescription, Dictionary<SimDescription, Relationship>> a in Relationship.sAllRelationships)
                foreach (SimDescription b in a.Value.Keys)
                {
                    if (b == null || a.Key == null) continue;
                    foreach (SimDescription o in new SimDescription[] { a.Key, b })
                    {
                        bool gen = (o.SimDescriptionId & 1UL) != 0;
                        if (!gen) continue;  // EA's ids: EA's business
                        int act = SeedRules.RelationAction(saved.ContainsKey(o.SimDescriptionId) || o.Household != null, true, false);
                        if (act == SeedRules.kRelStrip) { if (!strip.Contains(a.Value[b])) strip.Add(a.Value[b]); break; }
                    }
                }
            foreach (Relationship r in strip)
            {
                try { Relationship.RemoveRelationship(r); cRelStripped++; } catch (Exception) { }
                SeedSims.Say("atlas:seed save strip relationship (N2 last resort): a generated id not in the save");
            }
        }

        public static void Quit()
        {
            sLive.Clear(); sPending.Clear(); sGone.Clear(); cEvictLeft = -1;
        }

        public static string Counters()
        {
            string p = "";
            foreach (string k in SeedRules.kVerdicts) { int n; if (sPromoted.TryGetValue(k, out n)) p += " promote." + k + "=" + n; }
            int s; if (sPromoted.TryGetValue("save", out s)) p += " promote.save=" + s;
            return "created=" + cCreated + " createFail=" + cCreateFail + " idClash=" + cIdClash + " evicted=" + cEvicted + " live=" + sLive.Count
                + " pending=" + sPending.Count + " traitMiss=" + cTraitMiss + " careerMiss=" + cCareerMiss + " passes=" + cPasses
                + " saveOutside=" + cSaveOutside + " relStripped=" + cRelStripped + " gateRefused=" + cGateRefused
                + " savePromoted=" + cSavePromoted + p;
        }

        public static void Fill(Dictionary<string, object> r)
        {
            r["created"] = cCreated; r["createFail"] = cCreateFail; r["idClash"] = cIdClash; r["evicted"] = cEvicted; r["live"] = sLive.Count;
            r["pending"] = sPending.Count; r["traitMiss"] = cTraitMiss; r["careerMiss"] = cCareerMiss; r["relStripped"] = cRelStripped;
            r["saveOutside"] = cSaveOutside; r["savePromoted"] = cSavePromoted; r["gateRefused"] = cGateRefused;
            int t = 0; foreach (int v in sPromoted.Values) t += v; r["promoted"] = t;
            r["evictLeft"] = cEvictLeft;  // -1 = no leak check yet
            foreach (string k in SeedRules.kVerdicts) { int n; r["promote." + k] = sPromoted.TryGetValue(k, out n) ? n : 0; }
            int sv; r["promote.save"] = sPromoted.TryGetValue("save", out sv) ? sv : 0;
        }
    }
}
