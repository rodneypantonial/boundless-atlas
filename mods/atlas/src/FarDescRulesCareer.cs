// Pure rules of the career and StoryAction-constructor class (b) sites (FarDescSitesCareer.cs, docs/045 §8.2): the
// facet filters (supersets of EA's pool rules), the multi-draw without replacement and the uniform interleave of
// stored households into a shuffled list. No game types: compiled into the mod and into the offline self-test
// (tools/selftest/fardesc/FarDescTestCareer.cs).
using System.Collections.Generic;

namespace Atlas
{
    public static class FarDescRulesCareer
    {
        // EA's CASAgeGenderFlags values [verified, decompiled enum]
        public const uint kToddler = 0x2, kChild = 0x4, kYoungAdult = 0x10, kAdult = 0x20, kElder = 0x40, kHuman = 0x100;

        // a human with no occupation, young adult or older (coworker pools: Occupation.AddCoworker, PrivateEye)
        public static FarDescCore.FacetFilter YoungAdultUpFree()
        {
            FarDescCore.FacetFilter f = new FarDescCore.FacetFilter();
            f.AgeGenderSpeciesAny = kYoungAdult | kAdult | kElder; f.SpeciesIs = kHuman; f.FlagsNone = FarDescCore.kFEmployed;
            return f;
        }

        // a human adult or elder with no occupation (Career.ChooseBoss, the professor fallback)
        public static FarDescCore.FacetFilter AdultElderFree()
        {
            FarDescCore.FacetFilter f = new FarDescCore.FacetFilter();
            f.AgeGenderSpeciesAny = kAdult | kElder; f.SpeciesIs = kHuman; f.FlagsNone = FarDescCore.kFEmployed;
            return f;
        }

        // a human in the career with this key (AcademicCareer professors; degree and level are decided after the load)
        public static FarDescCore.FacetFilter InCareer(uint careerKey)
        {
            FarDescCore.FacetFilter f = new FarDescCore.FacetFilter();
            f.SpeciesIs = kHuman; f.CareerKey = careerKey; f.FlagsAll = FarDescCore.kFEmployed;
            return f;
        }

        // a toddler or a child of any species (Daycare: a household is a candidate only with such a member)
        public static FarDescCore.FacetFilter Kids()
        {
            FarDescCore.FacetFilter f = new FarDescCore.FacetFilter();
            f.AgeGenderSpeciesAny = kToddler | kChild;
            return f;
        }

        // Draws without replacement over resident candidates 0 .. residentCount-1 and the far ids until `need`
        // candidates were accepted or the pool is empty; every drawn candidate leaves the pool (accepted or not). The
        // order in which candidates are decided is a uniform random order of the full pool, so the accepted ones are
        // exactly those of EA's loop over the joined pool (EA redraws a candidate its "consider" test refuses without
        // removing it: that changes nothing but the number of draws, and the endless loop when only such candidates
        // are left, which this ends). Returns the need left (0 = done). scratch: residentCount + far.Count ints.
        public static int DrawN(int residentCount, IList<ulong> far, FarDescCore.IPickSource src, int need, int[] scratch)
        {
            int n = residentCount + (far != null ? far.Count : 0);
            for (int i = 0; i < n; i++) scratch[i] = i;
            while (n > 0 && need > 0)
            {
                int k = src.Rand(n), c = scratch[k];
                bool ok = c < residentCount ? src.AcceptResident(c) : src.AcceptFar(far[c - residentCount]);
                if (ok) need--;
                scratch[k] = scratch[--n];
            }
            return need;
        }

        public delegate int RandFn(int n);

        // The next element of a uniform interleave of `storedLeft` stored elements into a list walked in its own
        // (already random) order with `residentLeft` elements left: -1 = take the list's next element, else the index
        // of the stored element to take (uniform). No draw while nothing is stored (EA's own walk, same draws).
        public static int NextFrom(int residentLeft, int storedLeft, RandFn rand)
        {
            if (storedLeft <= 0) return -1;
            int k = rand(residentLeft + storedLeft);
            return k < storedLeft ? k : -1;
        }

        // One call of a site's EA body (FarDescSitesCareer wrappers): which object, how many draw-method calls it made so
        // far, whether the stored draw lost a candidate to a failed load (the site then reports the slot unfilled). Nested
        // site calls (a job change inside a draw can start another career's) stack through Prev.
        public sealed class Call { public object Self; public int N; public bool Lost; public Call Prev; }
        // the draw-method call `stage` (0-based) of the site call on top when it is on `self`, else null (then the draw
        // method runs as EA's); every call on `self` counts
        public static Call Stage(Call top, object self, int stage)
        {
            if (top == null || top.Self != self) return null;
            return top.N++ == stage ? top : null;
        }

        // ---- professor refresh (spec: docs/045 §8.2). A degree needs a professor when the one on record is missing,
        // invalid or dead; filling one degree never changes another's record, so the vacant set is taken up front.
        // Each vacant degree then takes the first pool tier that yields a Sim; a tier may also end the search
        // (stop: a drawn stored Sim could not come back, so the later tiers must not run). ----
        public delegate bool HeldFn(int degree);
        public static List<int> Vacant(int first, int last, HeldFn held)
        {
            List<int> l = new List<int>();
            for (int d = first; d <= last; d++) if (!held(d)) l.Add(d);
            return l;
        }
        public delegate object TierFn(int tier, out bool stop);
        public static object FirstTier(int tiers, TierFn tier)
        {
            for (int t = 0; t < tiers; t++)
            {
                bool stop;
                object r = tier(t, out stop);
                if (r != null || stop) return r;
            }
            return null;
        }
    }
}
