// Pure parts of the far description store (docs/045 §3, packages MH-0..MH-9): the facet row, the superset filter and
// the rejection draw of class (b) picks, the related set R with its pin closure, the store record frame, the move
// gate, the closed forms applied at materialisation and the counter names. No game types, so tools/selftest/fardesc
// checks this file offline (FarDesc.cs is the game half).
//
// Rules this file holds by construction:
// - The facet filter is a superset of the site's own test: every field it constrains is one EA's test requires
//   (FacetFilter.Accepts never rejects a row whose Sim EA would accept). A site whose test cannot be put as facets
//   gets no filter: it is refused as "facets-not-expressible" and falls back to the resident set (mhPickFallback).
// - The draw is a uniform random permutation cut at the first accepted candidate (draw, test, remove on reject), so
//   the result is uniform over every valid candidate of the full pool, resident and far (docs/045 C-045-6; the
//   self-test enumerates small pools exactly and checks a large one by frequency).
// - R is closed: household Sims, the selected Sim, unknown-scope Sims, near Sims, special households and every Sim
//   a resident Sim holds an edge to are resident; a household is resident when any member is; repeated to a fixpoint.
//   A far group is a connected set of far households (edges between far Sims join groups); a group moves as one.
// - Integer arithmetic only in the record and facets; the record has a CRC over every byte before it.
using System;
using System.Collections.Generic;

namespace Atlas
{
    public static class FarDescCore
    {
        public const string kVersion = "0.1.0-mh";
        public const long kTicksPerDay = 54000, kTicksPerHour = 2250;  // TS3W.exe sim clock [verified, FreezeCore]

        // ---- reason codes (refusals and resident reasons; stable numbers, text by Reason) ----

        public const int kOk = 0,
            // resident reasons (R)
            kRHousehold = 1, kRSelected = 2, kRUnknown = 3, kRNear = 4, kRSpecial = 5, kRRelated = 6, kRPinned = 7,
            kRHouseholdMate = 8, kRGroupTooBig = 9, kRNoRecord = 10, kRInstantiated = 11, kRHomeLot = 12, kRInventory = 13,
            // move gate
            kGOff = 20, kGNotSimThread = 21, kGNotLive = 22, kGPaused = 23, kGCas = 24, kGBuild = 25, kGTravel = 26,
            kGSaving = 27, kGStore = 28, kGStoodDown = 29, kGLoading = 30,
            // move steps
            kMExport = 40, kMStorePut = 41, kMStoreGet = 42, kMFrame = 43, kMImport = 44, kMFidelity = 45, kMRemove = 46,
            kMEvictLeft = 47, kMCrc = 48, kMIdClash = 49, kMNotFound = 50, kMRollback = 51,
            // picks
            kPNoFacets = 60, kPUnhooked = 61, kPWeighted = 62;

        public static string Reason(int code)
        {
            switch (code)
            {
                case kOk: return "ok";
                case kRHousehold: return "household"; case kRSelected: return "selected"; case kRUnknown: return "unknown-scope";
                case kRNear: return "near"; case kRSpecial: return "special-household"; case kRRelated: return "related";
                case kRPinned: return "pinned"; case kRHouseholdMate: return "household-mate"; case kRGroupTooBig: return "group-too-big";
                case kRNoRecord: return "no-record"; case kRInstantiated: return "instantiated"; case kRHomeLot: return "home-lot-resident";
                case kRInventory: return "shared-inventory";
                case kGOff: return "off"; case kGNotSimThread: return "not-sim-thread"; case kGNotLive: return "not-live";
                case kGPaused: return "paused"; case kGCas: return "cas"; case kGBuild: return "build"; case kGTravel: return "travel";
                case kGSaving: return "saving"; case kGStore: return "store-failed"; case kGStoodDown: return "stood-down";
                case kGLoading: return "loading";
                case kMExport: return "export"; case kMStorePut: return "store-put"; case kMStoreGet: return "store-get";
                case kMFrame: return "frame"; case kMImport: return "import"; case kMFidelity: return "fidelity"; case kMRemove: return "remove";
                case kMEvictLeft: return "evict-left"; case kMCrc: return "crc"; case kMIdClash: return "id-clash";
                case kMNotFound: return "not-found"; case kMRollback: return "rollback";
                case kPNoFacets: return "facets-not-expressible"; case kPUnhooked: return "unhooked"; case kPWeighted: return "weighted";
                default: return "code-" + code;
            }
        }

        // ---- move gate (hard rule: sim thread, between ticks, live mode only) ----

        public struct GateInput
        {
            public bool On, StoodDown, SimThread, Loading, Live, Paused, Cas, Build, Travel, Saving, StoreOk;
        }

        // kOk when a move (evict or materialise) may run now, else the first reason it may not
        public static int MoveGate(GateInput g)
        {
            if (!g.On) return kGOff;
            if (g.StoodDown) return kGStoodDown;
            if (!g.SimThread) return kGNotSimThread;
            if (g.Loading) return kGLoading;
            if (g.Travel) return kGTravel;
            if (g.Saving) return kGSaving;
            if (g.Cas) return kGCas;
            if (g.Build) return kGBuild;
            if (!g.Live) return kGNotLive;
            if (g.Paused) return kGPaused;
            if (!g.StoreOk) return kGStore;
            return kOk;
        }

        // Load-back inside a by-id lookup (Rodney, docs/045 §8 item 1: lookups load inline, so the answer is vanilla):
        // paused, CAS, build, a save, travel and a load in progress do not stop it. It only restores EA's own object and
        // no sim time passes. Moving out stays on MoveGate; off, stood down (no store key: during a load the index is
        // empty and the store closed until Begin), another thread and menus still refuse.
        public static int LookupGate(GateInput g)
        {
            bool modal = g.Cas || g.Build || g.Travel || g.Loading;
            g.Saving = false; g.Cas = false; g.Build = false; g.Paused = false; g.Travel = false; g.Loading = false;
            if (modal) g.Live = true;
            return MoveGate(g);
        }

        // Enable=1 (automatic eviction) stays refused while this is not null (F18, docs/045 §8, gap G-653): holders that
        // keep a Sim by id resolve it through the three hooked Finds or an MH-1 walk (per-field census reviewed, no bypass:
        // docs/data/fd-byid-holders.csv), but no soak with mhEvictLeft 0 has run.
        public static string Enable1Refusal() { return "enable-1-refused: no soak with mhEvictLeft 0 (G-653): Enable=3 tests only"; }

        // ---- facet row (64 bytes = 8 words, docs/045 §3.4 item 1) ----
        //   w0 Sim id            w1 home lot id        w2 traits 0-63       w3 traits 64-127
        //   (a stored Sim has no home lot: w1 = its household's family funds, low 32 | blood-relation root bits, high 32;
        //   FarDescRulesTownie.PackW1. Flags bit 15 = FarDescRulesTownie.kFRoleValid)
        //   w4 age|gender|species flags (EA's CASAgeGenderFlags, low 32) | occult bits (high 32)
        //   w5 career key (low 32) | career level (8) | celebrity level (8) | flags (16)
        //   w6 home world (low 32) | household key low 32 (high 32)
        //   w7 stamp: sim ticks the row was computed at
        public const int kFacetWords = 8, kFacetBytes = 64;

        public const int kFPartner = 1, kFPregnant = 2, kFDead = 4, kFService = 8, kFRole = 16, kFCelebrity = 32,
            kFEmployed = 64, kFStudent = 128, kFHasHome = 256, kFOccult = 512, kFElderly = 1024, kFFemale = 2048;

        public struct Facets
        {
            public ulong Id, HomeLot, Traits0, Traits1;
            public uint AgeGenderSpecies, Occult, CareerKey, World, HouseholdKey;
            public int CareerLevel, Celebrity, Flags;
            public long Stamp;
        }

        public static void Pack(Facets f, ulong[] row, int at)
        {
            row[at] = f.Id; row[at + 1] = f.HomeLot; row[at + 2] = f.Traits0; row[at + 3] = f.Traits1;
            row[at + 4] = f.AgeGenderSpecies | (ulong)f.Occult << 32;
            row[at + 5] = f.CareerKey | (ulong)(byte)Clamp(f.CareerLevel, 0, 255) << 32 | (ulong)(byte)Clamp(f.Celebrity, 0, 255) << 40 | (ulong)(ushort)f.Flags << 48;
            row[at + 6] = f.World | (ulong)f.HouseholdKey << 32;
            row[at + 7] = (ulong)f.Stamp;
        }

        public static Facets Unpack(ulong[] row, int at)
        {
            Facets f;
            f.Id = row[at]; f.HomeLot = row[at + 1]; f.Traits0 = row[at + 2]; f.Traits1 = row[at + 3];
            f.AgeGenderSpecies = (uint)row[at + 4]; f.Occult = (uint)(row[at + 4] >> 32);
            f.CareerKey = (uint)row[at + 5]; f.CareerLevel = (int)(byte)(row[at + 5] >> 32); f.Celebrity = (int)(byte)(row[at + 5] >> 40);
            f.Flags = (int)(ushort)(row[at + 5] >> 48);
            f.World = (uint)row[at + 6]; f.HouseholdKey = (uint)(row[at + 6] >> 32);
            f.Stamp = (long)row[at + 7];
            return f;
        }

        static int Clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

        // traits: EA's trait guid is hashed to a bit (0-127); several traits can share a bit, so a trait test on the
        // bitmap is a superset test only (a set bit means "may have it"; a clear bit means "has none that maps here")
        public static int TraitBit(ulong traitGuid) { return (int)(M(traitGuid) & 127); }
        public static void SetTrait(ref Facets f, ulong traitGuid)
        {
            int b = TraitBit(traitGuid);
            if (b < 64) f.Traits0 |= 1UL << b; else f.Traits1 |= 1UL << (b - 64);
        }
        public static bool MayHaveTrait(Facets f, ulong traitGuid)
        {
            int b = TraitBit(traitGuid);
            return b < 64 ? (f.Traits0 & 1UL << b) != 0 : (f.Traits1 & 1UL << (b - 64)) != 0;
        }

        // 32-bit key of a name (career, world): FNV-1a of the ASCII, never 0
        public static uint Key32(string s)
        {
            if (string.IsNullOrEmpty(s)) return 0;
            uint h = 2166136261;
            for (int i = 0; i < s.Length; i++) { h ^= (byte)s[i]; h *= 16777619; }
            return h == 0 ? 1u : h;
        }

        public static ulong M(ulong z)
        {
            z += 0x9E3779B97F4A7C15UL;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9UL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBUL;
            return z ^ (z >> 31);
        }

        // ---- superset filter (docs/045 §3.4 item 2) ----

        public sealed class FacetFilter
        {
            public uint AgeGenderSpeciesAny;    // the row's flags must share a bit with this in each group the mask names; 0 = any
            public uint AgeMask = 0x7F, GenderMask = 0x3000, SpeciesMask = 0xCF00;  // EA's CASAgeGenderFlags masks [verified, decompiled enum]
            public uint SpeciesIs;              // species is a value, not flags (Cat = Human | Horse): row species == this; 0 = any
            public uint OccultAny, OccultNone;  // OccultAny: row shares a bit; OccultNone: row has none of these bits
            public uint CareerKey;              // 0 = any
            public int CareerLevelMin = 0, CareerLevelMax = 255, CelebrityMin = 0;
            public int FlagsAll, FlagsNone;     // row has every FlagsAll bit and no FlagsNone bit
            public uint World;                  // 0 = any
            public ulong[] TraitsAny;           // row may have at least one (bitmap superset); null = any
            public ulong[] TraitsNone;          // listed only when EA rejects them; a set bit cannot reject (shared bits)
            public string Site;                 // census key of the site this filter belongs to

            public bool Accepts(Facets f)
            {
                if (AgeGenderSpeciesAny != 0)
                {
                    uint a = AgeGenderSpeciesAny, r = f.AgeGenderSpecies;
                    if ((a & AgeMask) != 0 && (r & a & AgeMask) == 0) return false;
                    if ((a & GenderMask) != 0 && (r & a & GenderMask) == 0) return false;
                    if ((a & SpeciesMask) != 0 && (r & a & SpeciesMask) == 0) return false;  // superset only: species shares bits
                }
                // species 0 (None) passes: EA's IsHuman takes Human or None, so a species test may not refuse it
                if (SpeciesIs != 0 && (f.AgeGenderSpecies & SpeciesMask) != SpeciesIs && (f.AgeGenderSpecies & SpeciesMask) != 0) return false;
                if (OccultAny != 0 && (f.Occult & OccultAny) == 0) return false;
                if (OccultNone != 0 && (f.Occult & OccultNone) != 0) return false;
                if (CareerKey != 0 && f.CareerKey != CareerKey) return false;
                if (f.CareerLevel < CareerLevelMin || f.CareerLevel > CareerLevelMax) return false;
                if (f.Celebrity < CelebrityMin) return false;
                if ((f.Flags & FlagsAll) != FlagsAll || (f.Flags & FlagsNone) != 0) return false;
                if (World != 0 && f.World != World) return false;
                if (TraitsAny != null)
                {
                    bool any = false;
                    for (int i = 0; i < TraitsAny.Length && !any; i++) any = MayHaveTrait(f, TraitsAny[i]);
                    if (!any) return false;
                }
                // TraitsNone is never used to reject: a set bit may belong to another trait (superset rule)
                return true;
            }
        }

        // store order of two stored Sims (FarDesc.FarSimIds): eviction stamp, then group id, then place in the group
        public static int CompareStoreOrder(long stampA, ulong groupA, int placeA, long stampB, ulong groupB, int placeB)
        {
            if (stampA != stampB) return stampA < stampB ? -1 : 1;
            if (groupA != groupB) return groupA < groupB ? -1 : 1;
            return placeA.CompareTo(placeB);
        }

        // ---- rejection draw over the full pool (docs/045 §3.4 items 2-3) ----

        public interface IPickSource
        {
            int Rand(int n);                 // uniform integer in 0 .. n-1 (EA's draw in the game, a test stream offline)
            bool AcceptResident(int index);  // EA's own test on resident candidate index
            bool AcceptFar(ulong id);        // materialise, then EA's own test on the real object
        }

        public struct PickResult { public int Resident; public ulong Far; public int Draws, FarLoads, FarRejected; public bool Found; }

        // Resident candidates 0 .. residentCount-1 and the far ids that passed the superset filter. scratch: an int
        // array of at least residentCount + far.Count (no allocation per pick). Result: Found with Resident >= 0 or Far.
        public static PickResult Pick(int residentCount, IList<ulong> far, IPickSource src, int[] scratch)
        {
            PickResult r = new PickResult(); r.Resident = -1;
            int n = residentCount + (far != null ? far.Count : 0);
            for (int i = 0; i < n; i++) scratch[i] = i;
            while (n > 0)
            {
                int k = src.Rand(n), c = scratch[k];
                r.Draws++;
                bool ok;
                if (c < residentCount) ok = src.AcceptResident(c);
                else { r.FarLoads++; ok = src.AcceptFar(far[c - residentCount]); if (!ok) r.FarRejected++; }
                if (ok)
                {
                    r.Found = true;
                    if (c < residentCount) r.Resident = c; else r.Far = far[c - residentCount];
                    return r;
                }
                scratch[k] = scratch[--n];  // remove the rejected candidate, draw again over the rest
            }
            return r;
        }

        // ---- related set R and far groups (docs/045 §3.1, §3.6 item 2) ----

        public const int kSimHousehold = 1, kSimSelected = 2, kSimUnknown = 4, kSimNear = 8, kSimPinned = 16, kSimInstantiated = 32,
            kSimHomeLot = 64, kSimInventory = 128;
        public const int kEdgeRelationship = 1, kEdgeGenealogy = 2, kEdgeCoworker = 3, kEdgeInventory = 4, kEdgeUrnstone = 5,
            kEdgeOther = 6;

        public sealed class Graph
        {
            readonly Dictionary<ulong, int> mIndex = new Dictionary<ulong, int>();
            readonly List<ulong> mIds = new List<ulong>(), mHh = new List<ulong>();
            readonly List<int> mFlags = new List<int>();
            readonly List<int> mEdgeA = new List<int>(), mEdgeB = new List<int>(), mEdgeKind = new List<int>();
            readonly Dictionary<ulong, bool> mSpecialHh = new Dictionary<ulong, bool>();
            public int UnknownEdges;   // edges to ids not added as Sims (kept resident side: counted, never far)

            public int Count { get { return mIds.Count; } }
            public ulong Id(int i) { return mIds[i]; }
            public ulong Household(int i) { return mHh[i]; }

            // household 0 = none (a dead Sim in an urnstone, a description outside every household): no mates
            public int AddSim(ulong id, ulong household, int flags)
            {
                int i;
                if (mIndex.TryGetValue(id, out i)) { mFlags[i] |= flags; return i; }
                i = mIds.Count; mIndex[id] = i; mIds.Add(id); mHh.Add(household); mFlags.Add(flags);
                return i;
            }
            public void SpecialHousehold(ulong household) { mSpecialHh[household] = true; }
            public void AddEdge(ulong a, ulong b, int kind)
            {
                int ia, ib;
                bool ha = mIndex.TryGetValue(a, out ia), hb = mIndex.TryGetValue(b, out ib);
                if (!ha || !hb)
                {
                    // a holder that is not a listed Sim (a disposed description, an urnstone ghost): pin the listed end
                    UnknownEdges++;
                    if (ha) mFlags[ia] |= kSimPinned;
                    if (hb) mFlags[ib] |= kSimPinned;
                    return;
                }
                if (ia == ib) return;
                mEdgeA.Add(ia); mEdgeB.Add(ib); mEdgeKind.Add(kind);
            }

            // pin-rules begin (Graph.Compute; FarDescSites.kPinRulesHash)
            // Fills reason[i] (kOk = far) and group[i] (far group number, -1 resident). maxGroupSims: a larger far group
            // stays resident (kRGroupTooBig). Returns the number of far groups.
            public int Compute(int maxGroupSims, int[] reason, int[] group)
            {
                int n = mIds.Count;
                List<int>[] adj = new List<int>[n];
                for (int e = 0; e < mEdgeA.Count; e++)
                {
                    int a = mEdgeA[e], b = mEdgeB[e];
                    (adj[a] ?? (adj[a] = new List<int>())).Add(b);
                    (adj[b] ?? (adj[b] = new List<int>())).Add(a);
                }
                Dictionary<ulong, List<int>> members = new Dictionary<ulong, List<int>>();
                for (int i = 0; i < n; i++)
                {
                    List<int> l;
                    if (!members.TryGetValue(mHh[i], out l)) members[mHh[i]] = l = new List<int>();
                    l.Add(i);
                    group[i] = -1;
                    int f = mFlags[i];
                    reason[i] = (f & kSimHousehold) != 0 ? kRHousehold : (f & kSimSelected) != 0 ? kRSelected : (f & kSimUnknown) != 0 ? kRUnknown
                        : (f & kSimNear) != 0 ? kRNear : (f & kSimInstantiated) != 0 ? kRInstantiated : (f & kSimHomeLot) != 0 ? kRHomeLot
                        : (f & kSimInventory) != 0 ? kRInventory : (f & kSimPinned) != 0 ? kRPinned : mSpecialHh.ContainsKey(mHh[i]) ? kRSpecial : kOk;
                }
                // household Sims' direct relations are "related"; everything after that pins ("pinned")
                Queue<int> q = new Queue<int>();
                for (int i = 0; i < n; i++) if (reason[i] != kOk) q.Enqueue(i);
                while (q.Count > 0)
                {
                    int i = q.Dequeue();
                    if (mHh[i] != 0) foreach (int m in members[mHh[i]]) if (reason[m] == kOk) { reason[m] = kRHouseholdMate; q.Enqueue(m); }
                    if (adj[i] == null) continue;
                    bool fromH = reason[i] == kRHousehold || reason[i] == kRSelected || reason[i] == kRUnknown;
                    foreach (int j in adj[i]) if (reason[j] == kOk) { reason[j] = fromH ? kRRelated : kRPinned; q.Enqueue(j); }
                }
                // far groups: connected components of far Sims (household mates and edges)
                int groups = 0;
                List<int> comp = new List<int>();
                for (int s = 0; s < n; s++)
                {
                    if (reason[s] != kOk || group[s] >= 0) continue;
                    comp.Clear(); group[s] = groups; q.Enqueue(s);
                    while (q.Count > 0)
                    {
                        int i = q.Dequeue(); comp.Add(i);
                        if (mHh[i] != 0) foreach (int m in members[mHh[i]]) if (group[m] < 0) { group[m] = groups; q.Enqueue(m); }
                        if (adj[i] != null) foreach (int j in adj[i]) if (group[j] < 0) { group[j] = groups; q.Enqueue(j); }
                    }
                    if (comp.Count > maxGroupSims) { foreach (int i in comp) { reason[i] = kRGroupTooBig; group[i] = -1; } }
                    else groups++;
                }
                return groups;
            }
            // pin-rules end
        }

        // ---- store record frame (docs/045 §3.8) ----
        // "FDR1", version, group id, world key, stamp ticks, section count, then per section (tag, length, bytes), then a
        // CRC-32 of everything before it. Sections: kSecSims (u64 ids), kSecFacets (8 u64 per Sim), kSecHousehold (one per
        // household: u64 household id, then EA's export: key table bytes, id table u64[], script bytes), kSecPairs (EA's
        // relationship export of the pairs between the group's households), kSecUpkeep (closed-form inputs).
        public const uint kMagic = 0x31524446;  // "FDR1"
        public const int kRecordVersion = 1, kMaxRecordBytes = 8 << 20, kMaxSections = 4096;
        public const int kSecSims = 1, kSecFacets = 2, kSecHousehold = 3, kSecPairs = 4, kSecUpkeep = 5, kSecCensus = 6;

        public sealed class Record
        {
            public ulong GroupId, WorldKey; public long Stamp;
            public readonly List<int> Tags = new List<int>();
            public readonly List<byte[]> Data = new List<byte[]>();
            public void Add(int tag, byte[] data) { Tags.Add(tag); Data.Add(data); }
            public byte[] First(int tag) { int i = Tags.IndexOf(tag); return i < 0 ? null : Data[i]; }
            public int CountOf(int tag) { int c = 0; foreach (int t in Tags) if (t == tag) c++; return c; }
        }

        public static byte[] Encode(Record r)
        {
            int len = 4 + 4 + 8 + 8 + 8 + 4;
            for (int i = 0; i < r.Data.Count; i++) len += 8 + r.Data[i].Length;
            len += 4;
            if (len > kMaxRecordBytes || r.Data.Count > kMaxSections) return null;
            byte[] b = new byte[len];
            int p = 0;
            PutU32(b, ref p, kMagic); PutU32(b, ref p, kRecordVersion); PutU64(b, ref p, r.GroupId); PutU64(b, ref p, r.WorldKey);
            PutU64(b, ref p, (ulong)r.Stamp); PutU32(b, ref p, (uint)r.Data.Count);
            for (int i = 0; i < r.Data.Count; i++)
            {
                PutU32(b, ref p, (uint)r.Tags[i]); PutU32(b, ref p, (uint)r.Data[i].Length);
                Buffer.BlockCopy(r.Data[i], 0, b, p, r.Data[i].Length); p += r.Data[i].Length;
            }
            PutU32(b, ref p, Crc32(b, 0, p));
            return b;
        }

        // null and a reason code when the bytes are not a whole, valid record
        public static Record Decode(byte[] b, int length, out int why)
        {
            why = kMFrame;
            if (b == null || length < 40 || length > b.Length || length > kMaxRecordBytes) return null;
            int p = length - 4;
            if (GetU32(b, ref p) != Crc32(b, 0, length - 4)) { why = kMCrc; return null; }
            p = 0;
            if (GetU32(b, ref p) != kMagic || GetU32(b, ref p) != kRecordVersion) return null;
            Record r = new Record();
            r.GroupId = GetU64(b, ref p); r.WorldKey = GetU64(b, ref p); r.Stamp = (long)GetU64(b, ref p);
            uint count = GetU32(b, ref p);
            if (count > kMaxSections) return null;
            for (uint i = 0; i < count; i++)
            {
                if (p + 8 > length - 4) return null;
                int tag = (int)GetU32(b, ref p); uint n = GetU32(b, ref p);
                if (n > (uint)(length - 4 - p)) return null;
                byte[] d = new byte[n]; Buffer.BlockCopy(b, p, d, 0, (int)n); p += (int)n;
                r.Add(tag, d);
            }
            if (p != length - 4) return null;
            why = kOk;
            return r;
        }

        public static byte[] U64s(IList<ulong> v)
        {
            byte[] b = new byte[v.Count * 8]; int p = 0;
            for (int i = 0; i < v.Count; i++) PutU64(b, ref p, v[i]);
            return b;
        }
        public static ulong[] ToU64s(byte[] b)
        {
            if (b == null || b.Length % 8 != 0) return null;
            ulong[] v = new ulong[b.Length / 8]; int p = 0;
            for (int i = 0; i < v.Length; i++) v[i] = GetU64(b, ref p);
            return v;
        }

        // household section: id, key table, id table, script data (EA's managed export, DownloadContent.ExportManagedContent)
        public static byte[] HouseholdSection(ulong householdId, byte[] keyTable, ulong[] idTable, byte[] script)
        {
            byte[] b = new byte[8 + 4 + keyTable.Length + 4 + idTable.Length * 8 + 4 + script.Length]; int p = 0;
            PutU64(b, ref p, householdId);
            PutU32(b, ref p, (uint)keyTable.Length); Buffer.BlockCopy(keyTable, 0, b, p, keyTable.Length); p += keyTable.Length;
            PutU32(b, ref p, (uint)idTable.Length); for (int i = 0; i < idTable.Length; i++) PutU64(b, ref p, idTable[i]);
            PutU32(b, ref p, (uint)script.Length); Buffer.BlockCopy(script, 0, b, p, script.Length);
            return b;
        }
        public static bool ReadHouseholdSection(byte[] b, out ulong householdId, out byte[] keyTable, out ulong[] idTable, out byte[] script)
        {
            householdId = 0; keyTable = null; idTable = null; script = null;
            if (b == null || b.Length < 20) return false;
            int p = 0;
            householdId = GetU64(b, ref p);
            uint n = GetU32(b, ref p); if (n > (uint)(b.Length - p)) return false;
            keyTable = new byte[n]; Buffer.BlockCopy(b, p, keyTable, 0, (int)n); p += (int)n;
            if (p + 4 > b.Length) return false;
            n = GetU32(b, ref p); if ((ulong)n * 8 > (ulong)(b.Length - p)) return false;
            idTable = new ulong[n]; for (int i = 0; i < n; i++) idTable[i] = GetU64(b, ref p);
            if (p + 4 > b.Length) return false;
            n = GetU32(b, ref p); if (n != (uint)(b.Length - p)) return false;
            script = new byte[n]; Buffer.BlockCopy(b, p, script, 0, (int)n);
            return true;
        }

        static void PutU32(byte[] b, ref int p, uint v) { b[p++] = (byte)v; b[p++] = (byte)(v >> 8); b[p++] = (byte)(v >> 16); b[p++] = (byte)(v >> 24); }
        static void PutU64(byte[] b, ref int p, ulong v) { PutU32(b, ref p, (uint)v); PutU32(b, ref p, (uint)(v >> 32)); }
        static uint GetU32(byte[] b, ref int p) { uint v = (uint)(b[p] | b[p + 1] << 8 | b[p + 2] << 16 | b[p + 3] << 24); p += 4; return v; }
        static ulong GetU64(byte[] b, ref int p) { ulong lo = GetU32(b, ref p); return lo | (ulong)GetU32(b, ref p) << 32; }

        static uint[] sCrcTable;
        public static uint Crc32(byte[] b, int off, int len)
        {
            if (sCrcTable == null)
            {
                uint[] t = new uint[256];
                for (uint i = 0; i < 256; i++) { uint c = i; for (int k = 0; k < 8; k++) c = (c & 1) != 0 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[i] = c; }
                sCrcTable = t;
            }
            uint crc = 0xFFFFFFFFu;
            for (int i = off; i < off + len; i++) crc = sCrcTable[(crc ^ b[i]) & 0xFF] ^ (crc >> 8);
            return crc ^ 0xFFFFFFFFu;
        }

        // ---- closed forms applied at materialisation (MH-7, docs/045 §3.5) ----

        // Number of daily callbacks EA would have run in (t0, t1]: the callback fires at sim tick d * day + atTick.
        public static long DaysCrossed(long t0, long t1, long atTick)
        {
            if (t1 <= t0) return 0;
            return FloorDiv(t1 - atTick, kTicksPerDay) - FloorDiv(t0 - atTick, kTicksPerDay);
        }
        static long FloorDiv(long a, long b) { long q = a / b; if ((a % b != 0) && ((a < 0) != (b < 0))) q--; return q; }

        // Work days in (t0, t1]: days whose start hour lies in the interval and whose weekday (0 = Sunday, day 0 of the
        // sim clock) is in the mask.
        public static int WorkDays(long t0, long t1, int weekdayMask, long startTickOfDay)
        {
            if (t1 <= t0 || weekdayMask == 0) return 0;
            long first = FloorDiv(t0 - startTickOfDay, kTicksPerDay) + 1, last = FloorDiv(t1 - startTickOfDay, kTicksPerDay);
            int n = 0;
            for (long d = first; d <= last; d++) if ((weekdayMask & (1 << (int)(((d % 7) + 7) % 7))) != 0) n++;
            return n;
        }

        // One daily decay pass of a pair, k times, as EA's DecayAll does it for a pair that decays (the caller decides
        // which pairs decay, as EA's tests do): liking falls by perDay(liking) per day and stops at 0. perDay returns a
        // value <= 0 (EA's decay sum times the NPC multiplier; it may depend on the state the liking is in).
        public delegate float DecayStep(float liking);
        public static float DecayDays(float liking, long days, DecayStep perDay)
        {
            for (long d = 0; d < days && liking > 0f; d++)
            {
                liking += perDay(liking);
                if (liking < 0f) liking = 0f;
            }
            return liking;
        }

        // ---- counters (Status and the summary line; docs/045 §3.4, §3.6) ----

        public static readonly string[] kCounters = {
            "mhCensus", "mhStep", "mhRSize", "mhFarSims", "mhFarGroups", "mhPinned", "mhGroupTooBig", "mhShadowPasses",
            "mhEvict", "mhEvictSims", "mhEvictRefused", "mhEvictLeft", "mhMaterialise", "mhMaterialiseSims", "mhMaterialiseFail",
            "mhRollback", "mhStorePut", "mhStoreGet", "mhStoreFail", "mhStoreBytes", "mhStoreRecords", "mhFindMiss", "mhFindLoad",
            "mhFindGated", "mhMiniFind", "mhMiniMade", "mhPick", "mhPickFar", "mhPickFarRejected", "mhPickFallback", "mhUnhookedPick",
            "mhUpkeepDays", "mhUpkeepPairs", "mhUpkeepCareer", "mhSaveWrites", "mhSaveFail", "mhMinis", "mhErrors", "mhFidelityFail", "mhHookRefused", "mhLeakDropped",
            "mhDemoShared", "mhDemoUnshared", "mhDemoNoShare", "mhDemoPromLoads",
            "mhQuitReset", "mhQuitPendDropped", "mhQuitNativeLeft", "mhTowniePick", "mhTownieFacetSkip", "mhSiteCareer", "mhCareerCreate", "mhLegacyLoad", "mhLoadFailSkip", "mhSiteError", "mhNarrowRefused", "mhNarrowUnused", "mhNarrowCarried" };
    }
}
