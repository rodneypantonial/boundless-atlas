// Offline self-check of mods/atlas/src/RebaseWalk.cs on fake position types and fake holders (no game DLLs).
using System;
using System.Collections.Generic;

namespace Sims3.SimIFace
{
    public struct Vector3 { public float x, y, z; public Vector3(float a, float b, float c) { x = a; y = b; z = c; } }
    public struct Vector4 { public float x, y, z, w; }
    public struct Matrix44 { public Vector4 right, up, at, pos; }
}

namespace Fake
{
    using Sims3.SimIFace;
    public class Holder { public Vector3 mPos; public Vector3 mFar; public Holder mNext; public List<Vector3> mPath = new List<Vector3>(); public Vector3[] mArr; public Wrap mWrap; public object mBoxed; public Action mDone; public Matrix44 mMat; }
    public struct Wrap { public int mId; public Vector3 mAt; }
    public class Keyed { public Dictionary<Vector3, int> mByPos = new Dictionary<Vector3, int>(); }
    public class NoInit { public static Holder sHolder; public static Vector3 sPoint; }
    public class WithInit { public static Vector3 sPoint = new Vector3(5, 0, 5); public static Holder sHolder = new Holder(); }
    public struct Guid { public ulong mValue; }
    public class Effect { public Vector3 mPos; public Guid mParentId; }
    public class LotLike { public Matrix44 mInv; }
    public class Closure { public static Action Make(Vector3 v, List<string> sink) { return delegate { sink.Add(v.x.ToString()); }; } }
    // §8.8.41 sentinels: a tagged hit struct (GameObjectHit / ScenePickArgs shape), a zero-unset field, a family-named field
    public enum HitType { None, Obj }
    public struct Hit { public HitType mType; public Vector3 mPoint; }
    public class HitHolder { public Hit mHit; public Vector3 mPrev; public Vector3 mFacingDirection; public Vector3 mOther; public Vector3[] mPts; }
}

static class RebaseWalkTest
{
    static int sChecks, sFails;
    static void Chk(bool ok, string what) { sChecks++; if (!ok) { sFails++; Console.WriteLine("FAIL " + what); } }

    static Atlas.RebaseWalk New(int mode, int dx)
    {
        Atlas.RebaseWalk w = new Atlas.RebaseWalk();
        w.X0 = 64; w.X1 = 2048; w.Z0 = 64; w.Z1 = 2048;   // 0 outside: default (zero) vectors are no hits here
        w.Dx = dx; w.Dz = 0; w.Mode = mode;
        return w;
    }

    // "bench": walk time of a synthetic heap (objects with refs, a position, a list); compares walk builds offline
    static int Bench()
    {
        List<object> roots = new List<object>();
        Fake.Holder prev = null;
        for (int i = 0; i < 100000; i++)
        {
            Fake.Holder h = new Fake.Holder(); h.mPos = new Sims3.SimIFace.Vector3(100 + i % 1000, 0, 100); h.mNext = prev; h.mBoxed = "s" + (i % 7);
            h.mPath.Add(new Sims3.SimIFace.Vector3(1, 0, 1)); h.mArr = new Sims3.SimIFace.Vector3[2];
            prev = h; if (i % 10 == 0) roots.Add(h);
        }
        Atlas.RebaseWalk w = New(0, 32); w.BudgetMs = 1000; w.Yield = delegate { };
        int t0 = Environment.TickCount; w.Run(roots, null, null); int ms = Environment.TickCount - t0;
        Console.WriteLine("bench: " + w.Objects + " objects, " + w.Fields + " fields, " + ms + " ms (" + (ms * 1000.0 / Math.Max(1, w.Objects)).ToString("F2") + " us per object)");
        return 0;
    }

    // §8.8.29 RdRegistry: a census of a heap with many position-free roots; the registry walk (hit root types plus unseen
    // types, census depth) sees the same rows, counts and records as the full walk, on far fewer objects
    static Atlas.RebaseWalk Reg(int mode, Atlas.RebaseWalk census, List<object> roots, List<Type> statics, bool record)
    {
        Atlas.RebaseWalk w = New(mode, 32); w.Record = record; w.AddRow("shift Fake.Holder.mPos"); w.AddRow("shift Fake.Effect.mPos unless mParentId");
        if (census != null) { w.MaxDepth = census.HitDepth; w.Run(Atlas.RebaseWalk.RegistryRoots(roots, census), null, Atlas.RebaseWalk.RegistryStatics(statics, census)); }
        else w.Run(roots, null, statics);
        return w;
    }
    static void Registry()
    {
        List<object> roots = new List<object>();
        for (int i = 0; i < 2000; i++) { Fake.Closure c = new Fake.Closure(); roots.Add(c); }   // roots with nothing in them
        Fake.Holder deep = new Fake.Holder(); deep.mNext = new Fake.Holder(); deep.mNext.mNext = new Fake.Holder(); deep.mNext.mNext.mPos = new Sims3.SimIFace.Vector3(300, 0, 300);
        roots.Add(deep);
        Fake.Effect fx = new Fake.Effect(); fx.mPos = new Sims3.SimIFace.Vector3(400, 0, 400); roots.Add(fx);
        Fake.NoInit.sHolder = new Fake.Holder(); Fake.NoInit.sHolder.mPos = new Sims3.SimIFace.Vector3(500, 0, 500);
        List<Type> statics = new List<Type>(); statics.Add(typeof(Fake.NoInit)); statics.Add(typeof(Fake.Closure));
        Atlas.RebaseWalk census = Reg(0, null, roots, statics, false);
        Chk(census.HitRoots.Count == 3 && census.HitDepth == 2 && census.RootTypes.Count == 3, "registry: census finds 3 hit root types at depth 2 (" + census.HitRoots.Count + ", " + census.HitDepth + ")");
        Atlas.RebaseWalk full = Reg(0, null, roots, statics, true), reg = Reg(0, census, roots, statics, true);
        Chk(Atlas.RebaseWalk.Diff(full, reg) == null, "registry: equals the full walk (" + Atlas.RebaseWalk.Diff(full, reg) + ")");
        Chk(reg.Objects * 10 < full.Objects && reg.Recorded == 3, "registry: " + reg.Objects + " objects against " + full.Objects + ", 3 recorded");
        // a root of a type the census never saw is walked
        Fake.Keyed nk = new Fake.Keyed(); roots.Add(nk);
        Fake.LotLike nl = new Fake.LotLike(); nl.mInv.pos.x = 600; nl.mInv.pos.z = 600; roots.Add(nl);
        full = Reg(0, null, roots, statics, true); reg = Reg(0, census, roots, statics, true);
        Chk(Atlas.RebaseWalk.Diff(full, reg) == null && reg.Rows.ContainsKey("Fake.LotLike.mInv"), "registry: a new root type is walked, still equal");
        // a holder created later under a root type with no hits is a known gap: Diff names it (RdRegistry=2 falls back)
        Fake.Closure late = (Fake.Closure)roots[0]; Fake.Holder hid = new Fake.Holder(); hid.mPos = new Sims3.SimIFace.Vector3(700, 0, 700);
        Fake.Holder carrier = new Fake.Holder(); carrier.mNext = hid; roots.Add(carrier);   // Holder type has hits: found
        full = Reg(0, null, roots, statics, true); reg = Reg(0, census, roots, statics, true);
        Chk(Atlas.RebaseWalk.Diff(full, reg) == null && reg.Recorded == 4, "registry: a new holder under a hit root type is found");
        // one-way on the registry record: +d moves every recorded holder, -d brings each back bit for bit
        Chk(reg.Validate() && reg.Apply() == 4 && deep.mNext.mNext.mPos.x == 332 && fx.mPos.x == 432 && Fake.NoInit.sHolder.mPos.x == 532, "registry: one-way +d moves every holder");
        Atlas.RebaseWalk back = New(0, -32); back.Record = true; back.AddRow("shift Fake.Holder.mPos"); back.AddRow("shift Fake.Effect.mPos unless mParentId");
        back.MaxDepth = census.HitDepth; back.Run(Atlas.RebaseWalk.RegistryRoots(roots, census), null, Atlas.RebaseWalk.RegistryStatics(statics, census));
        Chk(back.Apply() == 4 && deep.mNext.mNext.mPos.x == 300 && fx.mPos.x == 400 && Fake.NoInit.sHolder.mPos.x == 500 && hid.mPos.x == 700, "registry: -d brings every holder back bit for bit");
        Fake.NoInit.sHolder = null;
    }

    // §8.8.41: "if <tag>" rows, zero-unset rows, fixed (world frame) holders and the family rule
    static Atlas.RebaseWalk SW(int mode, int dx)
    {
        Atlas.RebaseWalk w = new Atlas.RebaseWalk();
        w.X0 = 0; w.X1 = 2048; w.Z0 = 0; w.Z1 = 2048; w.Dx = dx; w.Dz = 0; w.Mode = mode;   // (0, 0) inside: the dropped column at dx < 0
        w.AddRow("shift Fake.Hit.mPoint if mType"); w.AddRow("shift Fake.HitHolder.mPrev zero-unset"); w.AddRow("shift Fake.HitHolder.mOther"); w.AddRow("shift Fake.HitHolder.mPts[]");
        return w;
    }
    static void Sentinels()
    {
        Fake.HitHolder unset = new Fake.HitHolder(), set = new Fake.HitHolder();
        set.mHit.mType = Fake.HitType.Obj; set.mHit.mPoint = new Sims3.SimIFace.Vector3(512, 3, 700); set.mPrev = new Sims3.SimIFace.Vector3(600, 2, 600);
        Atlas.RebaseWalk w = SW(0, -256); w.Record = true;
        w.Run(new object[] { unset, set }, null, null);
        Chk(w.Rows.ContainsKey("Fake.Hit.mPoint (mType unset)") && w.Rows["Fake.Hit.mPoint (mType unset)"].Kind == Atlas.RebaseWalk.Kind.Leave
            && w.Rows["Fake.Hit.mPoint"].Kind == Atlas.RebaseWalk.Kind.Shift && w.Rows["Fake.Hit.mPoint"].Hits == 1 && w.Rows["Fake.Hit.mPoint"].Dropped == 0,
            "if: a hit tagged None is an unset leave value; a tagged one is a shift hit (struct holder read through its container)");
        Chk(w.Rows.ContainsKey("Fake.HitHolder.mPrev (zero, unset)") && w.Rows["Fake.HitHolder.mPrev (zero, unset)"].Kind == Atlas.RebaseWalk.Kind.Leave
            && w.Rows["Fake.HitHolder.mPrev"].Hits == 1 && w.Rows["Fake.HitHolder.mPrev"].Dropped == 0, "zero-unset: (0, 0, 0) is unset, not in the dropped column; a set value is a shift hit");
        // without a row option (0, 0, 0) is a world position: in the dropped column at -256, and it refuses
        Chk(w.Rows.ContainsKey("Fake.HitHolder.mOther") && w.Rows["Fake.HitHolder.mOther"].Dropped == 2 && w.Block() != null && w.Block().StartsWith("shift positions in the dropped column: 2"),
            "zero without the option: a world position, counted in the dropped column (" + w.Block() + ")");
        // (0, y, 0) with y != 0 is not the unset sentinel
        Fake.HitHolder y = new Fake.HitHolder(); y.mPrev = new Sims3.SimIFace.Vector3(0, 1, 0); y.mHit.mPoint = new Sims3.SimIFace.Vector3(9, 0, 9); y.mOther = new Sims3.SimIFace.Vector3(900, 0, 900);
        Atlas.RebaseWalk wy = SW(0, -256); wy.Run(new object[] { y }, null, null);
        Chk(!wy.Rows.ContainsKey("Fake.HitHolder.mPrev (zero, unset)") && wy.Rows["Fake.HitHolder.mPrev"].Dropped == 1 && wy.Rows["Fake.Hit.mPoint (mType unset)"].Hits == 1,
            "zero-unset: (0, 1, 0) is a world position; an untagged hit at (9, 9) is still unset");
        // one-way: only the tagged hit and the set mPrev move; the unset ones keep their bits
        unset.mOther = set.mOther = new Sims3.SimIFace.Vector3(300, 0, 300);
        Atlas.RebaseWalk w1 = SW(0, -256); w1.Record = true; w1.Run(new object[] { unset, set }, null, null);
        Chk(w1.Block() == null && w1.Validate() && w1.Apply() == 4 && set.mHit.mPoint.x == 256 && set.mPrev.x == 344 && unset.mPrev.x == 0 && unset.mHit.mPoint.x == 0 && unset.mOther.x == 44,
            "one-way: tagged and set values move by the step, unset sentinels stay (0, 0, 0) (" + w1.Line() + ")");
        // round trip +d/-d over the tagged hit: bit-exact
        Atlas.RebaseWalk w2 = SW(2, 256); w2.Run(new object[] { unset, set }, null, null);
        Chk(w2.Mismatches == 0 && w2.Moved == 4 && set.mHit.mPoint.x == 256 && set.mHit.mPoint.z == 700, "round trip: +d/-d bit-exact on tagged and set values (" + w2.Line() + ")");
        // fixed holders: the world lot's position field and point array are left (world frame), its other fields shift
        Fake.HitHolder wl = new Fake.HitHolder(); wl.mOther = new Sims3.SimIFace.Vector3(0, 0, 0); wl.mPrev = new Sims3.SimIFace.Vector3(1024, 0, 1024);
        wl.mPts = new Sims3.SimIFace.Vector3[] { new Sims3.SimIFace.Vector3(0, 0, 0), new Sims3.SimIFace.Vector3(100, 0, 0) };
        Atlas.RebaseWalk wf = SW(0, -256); wf.Record = true; wf.Fixed[wl] = "mOther"; wf.Fixed[wl.mPts] = null;
        wf.Run(new object[] { wl }, null, null);
        Chk(wf.Rows["Fake.HitHolder.mOther (world frame)"].Kind == Atlas.RebaseWalk.Kind.Leave && wf.Rows["Fake.HitHolder.mPts[] (world frame)"].Hits == 2
            && wf.Rows["Fake.HitHolder.mPrev"].Kind == Atlas.RebaseWalk.Kind.Shift && wf.Block() == null && wf.Apply() == 1 && wl.mPrev.x == 768 && wl.mPts[1].x == 100 && wl.mOther.x == 0,
            "fixed: the world lot's corner (0, 0) and position are left, not in the dropped column; other fields still shift");
        // family rule: a key not in the table named for a direction, colour or rotation is leave; others stay unclassified
        Chk(Atlas.RebaseWalk.Family("A.B.mBuildBuyForward") == "direction" && Atlas.RebaseWalk.Family("A.B.mUp") == "direction" && Atlas.RebaseWalk.Family("A.B.mMeetUpConeDir") == "direction"
            && Atlas.RebaseWalk.Family("A.B.mSavedColors[]") == "colour" && Atlas.RebaseWalk.Family("A.B.mOldRotation") == "rotation" && Atlas.RebaseWalk.Family("A.B+C.mFwd") == "direction"
            && Atlas.RebaseWalk.Family("A.B.mPickUp") == null && Atlas.RebaseWalk.Family("A.B.mPosition") == null && Atlas.RebaseWalk.Family("A.B.mDirtPos") == null && Atlas.RebaseWalk.Family("A.B.Up") == "direction",
            "family: direction / colour / rotation names only");
        Fake.HitHolder fh = new Fake.HitHolder(); fh.mFacingDirection = new Sims3.SimIFace.Vector3(0, 0, 1); fh.mHit.mType = Fake.HitType.Obj; fh.mHit.mPoint = new Sims3.SimIFace.Vector3(400, 0, 400); fh.mOther = new Sims3.SimIFace.Vector3(900, 0, 900);
        Atlas.RebaseWalk wm = SW(0, -256); wm.Run(new object[] { fh }, null, null);
        Chk(wm.Rows["Fake.HitHolder.mFacingDirection"].Kind == Atlas.RebaseWalk.Kind.Leave && wm.Rows["Fake.HitHolder.mFacingDirection"].Family == "direction" && wm.Block() == null,
            "family: an unlisted direction field is leave and does not block");
        // table: the pond-set keys and their siblings carry the verified classes
        Atlas.RebaseWalk t = new Atlas.RebaseWalk();
        Chk(t.Table["Sims3.Gameplay.Core.DynamicSimFootprint.mDynamicFootprintVertices[]"] == Atlas.RebaseWalk.Kind.Derived
            && t.Table["Sims3.Gameplay.Objects.Environment.Sprinkler.mDiscourageFootprintPoints[]"] == Atlas.RebaseWalk.Kind.Shift
            && t.Table["Sims3.SimIFace.GameObjectHit.mPoint (mType unset)"] == Atlas.RebaseWalk.Kind.Leave && t.Table["Sims3.UI.ScenePickArgs.mWorldPos (mObjectType unset)"] == Atlas.RebaseWalk.Kind.Leave
            && t.Table["Sims3.Gameplay.Careers.CareerSelectionModel.mPrevPosition (zero, unset)"] == Atlas.RebaseWalk.Kind.Leave
            && t.Table["Sims3.Gameplay.Objects.SnowWaterFight+PlayWith+Definition.mHitPosition"] == Atlas.RebaseWalk.Kind.Leave,
            "table: footprint scratch derived, sprinkler polygon shift, unset hit / pick / camera rows leave, snowball scratch leave");
    }

    static int Main(string[] args)
    {
        if (args.Length > 0 && args[0] == "bench") return Bench();
        Fake.Holder a = new Fake.Holder(), b = new Fake.Holder();
        a.mPos = new Sims3.SimIFace.Vector3(100, 1, 200);
        a.mFar = new Sims3.SimIFace.Vector3(5000, 0, 5000);                   // outside the window: not a hit
        a.mNext = b; b.mNext = a;                                             // a cycle
        b.mPos = new Sims3.SimIFace.Vector3(2040, 0, 100);                     // in the dropped column of a +32 step
        a.mPath.Add(new Sims3.SimIFace.Vector3(300, 0, 300)); a.mPath.Add(new Sims3.SimIFace.Vector3(301, 0, 301));
        a.mArr = new Sims3.SimIFace.Vector3[] { new Sims3.SimIFace.Vector3(400, 0, 400) };
        a.mWrap.mAt = new Sims3.SimIFace.Vector3(500, 0, 500);
        a.mBoxed = new Sims3.SimIFace.Vector3(600, 0, 600);
        List<string> sink = new List<string>();
        a.mDone = Fake.Closure.Make(new Sims3.SimIFace.Vector3(700, 0, 700), sink);
        a.mMat.pos.x = 800; a.mMat.pos.z = 800;
        Fake.Keyed k = new Fake.Keyed(); k.mByPos[new Sims3.SimIFace.Vector3(900, 0, 900)] = 1;
        Fake.NoInit.sHolder = new Fake.Holder(); Fake.NoInit.sHolder.mPos = new Sims3.SimIFace.Vector3(1000, 0, 1000);
        Fake.NoInit.sPoint = new Sims3.SimIFace.Vector3(1100, 0, 1100);
        Type[] statics = { typeof(Fake.NoInit), typeof(Fake.WithInit) };
        object[] roots = { a, k };

        // dry run: counts only, nothing written
        Atlas.RebaseWalk w = New(0, 32);
        w.Run(roots, delegate(object r) { return r == a; }, statics);
        Dictionary<string, Atlas.RebaseWalk.Row> R = w.Rows;
        Chk(w.Objects >= 4 && w.Errors == 0 && !w.Truncated, "walk: objects visited, no error (" + w.Line() + ")");
        Chk(R.ContainsKey("Fake.Holder.mPos") && R["Fake.Holder.mPos"].Hits == 3, "walk: Holder.mPos found on a, b and the static holder (cycle walked once)");
        Chk(!R.ContainsKey("Fake.Holder.mFar"), "walk: a position outside the window is no hit");
        Chk(R.ContainsKey("Fake.Holder.mPath[]") && R["Fake.Holder.mPath[]"].Hits == 2, "walk: List<Vector3> elements keyed by the holding field");
        Chk(R.ContainsKey("Fake.Holder.mArr[]"), "walk: array elements");
        Chk(R.ContainsKey("Fake.Wrap.mAt"), "walk: a struct field inside a struct");
        Chk(R.ContainsKey("Fake.Holder.mBoxed"), "walk: a boxed position in an object field");
        bool closure = false; foreach (string key in R.Keys) closure |= key.StartsWith("Fake.Closure") && key.EndsWith(".v");
        Chk(closure, "walk: a closure's captured position through the delegate target");
        Chk(R.ContainsKey("Fake.Holder.mMat") && R["Fake.Holder.mMat"].Hits == 1, "walk: the pos row of a Matrix44");
        Atlas.RebaseWalk.Row keyRow = null; foreach (Atlas.RebaseWalk.Row r in R.Values) if (r.Key.StartsWith("Fake.Keyed.mByPos")) keyRow = r;
        Chk(keyRow != null && keyRow.Kind == Atlas.RebaseWalk.Kind.Refuse, "walk: a dictionary key position is refuse");
        Chk(R.ContainsKey("Fake.NoInit.sPoint") && w.UnreadFields == 2 && w.UnreadTypes == 1, "walk: statics read without an initializer, unread with one");
        Chk(R["Fake.Holder.mPos"].Dropped == 1 && R["Fake.Holder.mPos"].Household >= 1, "walk: dropped column and household scope counted");
        Chk(a.mPos.x == 100 && b.mPos.x == 2040, "walk: the dry run writes nothing");
        Chk(w.Block() != null && w.Block().StartsWith("unclassified"), "walk: unclassified hits block a slide");

        // round trip: every non-refuse hit moved by +32 and back, bit-exact
        Atlas.RebaseWalk t = New(2, 32);
        t.Run(roots, null, statics);
        Chk(t.Mismatches == 0 && t.Moved > 8 && a.mPos.x == 100 && a.mPath[1].x == 301 && a.mMat.pos.x == 800 && a.mWrap.mAt.x == 500, "walk: round trip exact (" + t.Line() + ")");

        // sliced: yield after every object; the result equals the one-slice walk (the queue is the resumable cursor)
        int ticks = 0;
        Atlas.RebaseWalk sl = New(0, 32); sl.BudgetMs = 0; sl.Yield = delegate { ticks++; };
        sl.Run(roots, delegate(object r) { return r == a; }, statics);
        bool same = sl.Rows.Count == R.Count && sl.Objects == w.Objects && sl.InWindow == w.InWindow;
        foreach (KeyValuePair<string, Atlas.RebaseWalk.Row> e in R) same &= sl.Rows.ContainsKey(e.Key) && sl.Rows[e.Key].Hits == e.Value.Hits && sl.Rows[e.Key].Household == e.Value.Household;
        Chk(same && ticks > 10 && sl.Slices == ticks + 1, "walk: resumed over " + ticks + " yields, same census as one slice (" + sl.Line() + ")");
        // sliced round trip: each hit goes back before the next yield, so the heap is whole at every yield
        bool whole = true; Atlas.RebaseWalk st = New(2, 32); st.BudgetMs = 0;
        st.Yield = delegate { whole &= a.mPos.x == 100 && a.mPath[0].x == 300 && a.mMat.pos.x == 800 && a.mWrap.mAt.x == 500; };
        st.Run(roots, null, statics);
        Chk(whole && st.Mismatches == 0 && st.Moved == t.Moved && st.Slices > 10, "walk: sliced round trip whole at every yield, same moves (" + st.Line() + ")");
        // the time cap: past MaxTotalMs the walk stops as truncated and blocks
        Atlas.RebaseWalk cap = New(0, 32); cap.BudgetMs = 0; cap.MaxTotalMs = -1; cap.Yield = delegate { };
        cap.Run(roots, null, statics);
        Chk(cap.Truncated && cap.Slices == 2 && cap.Block().StartsWith("walk-truncated"), "walk: past the time cap the sliced walk truncates and blocks");

        // one-way: classify everything, record the shift holders in a sliced census, validate, apply
        Atlas.RebaseWalk s = New(0, 32); s.Record = true;
        foreach (string key in R.Keys) s.Table[key] = Atlas.RebaseWalk.Kind.Leave;
        s.Table["Fake.Holder.mPos"] = Atlas.RebaseWalk.Kind.Shift; s.Table["Fake.Holder.mPath[]"] = Atlas.RebaseWalk.Kind.Shift;
        s.Table["Fake.Holder.mMat"] = Atlas.RebaseWalk.Kind.Shift; s.Table["Fake.Wrap.mAt"] = Atlas.RebaseWalk.Kind.Shift;
        s.Table["Fake.WithInit.sPoint"] = Atlas.RebaseWalk.Kind.Leave; s.Table["Fake.WithInit.sHolder"] = Atlas.RebaseWalk.Kind.Leave;
        Atlas.RebaseWalk pre = New(0, 32); foreach (KeyValuePair<string, Atlas.RebaseWalk.Kind> e in s.Table) pre.Table[e.Key] = e.Value;
        pre.Run(roots, null, statics);
        string blk = pre.Block();
        Chk(blk != null && (blk.StartsWith("refuse-class") || blk.StartsWith("shift positions in the dropped column")), "walk: refuse keys and dropped-column shift hits still block (" + blk + ")");
        b.mPos.x = 1000; k.mByPos.Clear();
        pre = New(0, 32); foreach (KeyValuePair<string, Atlas.RebaseWalk.Kind> e in s.Table) pre.Table[e.Key] = e.Value;
        pre.Run(roots, null, statics);
        Chk(pre.Block() == null, "walk: everything classified, nothing in the dropped column: no block (" + pre.Block() + ")");
        // a holder changed between slices: Validate fails (the caller censuses again)
        int k2 = 0; Atlas.RebaseWalk ch = New(0, 32); ch.Record = true; ch.BudgetMs = 0;
        foreach (KeyValuePair<string, Atlas.RebaseWalk.Kind> e in s.Table) ch.Table[e.Key] = e.Value;
        ch.Yield = delegate { if (++k2 == 3) a.mWrap.mAt.x = 501; };
        ch.Run(roots, null, statics);
        Chk(k2 >= 3 && ch.Recorded > 0 && !ch.Validate(), "walk: a holder changed after it was recorded fails Validate");
        a.mWrap.mAt.x = 500;
        s.BudgetMs = 0; s.Yield = delegate { };
        s.Run(roots, null, statics);
        Chk(s.Validate() && s.Recorded == 7, "walk: the sliced census validates, 7 shift holders recorded (" + s.Line() + ")");
        Chk(s.Apply() == 7 && s.Errors == 0, "walk: apply moves every recorded holder");
        Chk(a.mPos.x == 132 && b.mPos.x == 1032 && a.mPath[0].x == 332 && a.mMat.pos.x == 832 && a.mWrap.mAt.x == 532 && a.mBoxed is Sims3.SimIFace.Vector3 && ((Sims3.SimIFace.Vector3)a.mBoxed).x == 600,
            "walk: one-way moves shift rows only (" + s.Line() + ")");

        // bound
        Atlas.RebaseWalk m = New(0, 32); m.MaxObjects = 2; m.Run(roots, null, null);
        Chk(m.Truncated && m.Block().StartsWith("walk-truncated"), "walk: the object bound truncates and blocks");
        Atlas.RebaseWalk dd = New(0, 32); dd.MaxDepth = 0; dd.Run(new object[] { b }, null, null);
        Chk(dd.Objects == 1 && dd.DepthCut > 0 && dd.Rows.ContainsKey("Fake.Holder.mPos") && dd.Rows["Fake.Holder.mPos"].Hits == 1, "walk: the depth bound keeps the walk on the roots");
        Atlas.RebaseWalk.Forget(); Chk(Atlas.RebaseWalk.CachedTypes == 0, "walk: the type cache is cleared");

        // the classification table covers every key the live census showed (SV 12-04, two jobs); no key is unclassified
        string[] live = {
            "Sims3.Gameplay.Objects.Vehicles.StreetParking+ParkingSpot.Position", "Sims3.Gameplay.Objects.Counters.Cabinetry.mBuildBuyForward",
            "Sims3.Gameplay.Objects.Counters.Cabinetry.mBuildBuyPosition", "Sims3.Gameplay.Objects.Counters.Cabinetry.mNewForward", "Sims3.SimIFace.Quaternion.v",
            "Sims3.Gameplay.Core.Corners.mPoints[]", "Sims3.Gameplay.Core.Lot.mLotEntryPnts[]", "ScriptCore.VisualEffect.mFwd", "ScriptCore.VisualEffect.mPos",
            "ScriptCore.VisualEffect.mTargetPos", "ScriptCore.VisualEffect.mUp", "Sims3.Gameplay.Pools.SkatableTerrain.mOuterRouteVerts[][]",
            "Sims3.Gameplay.Core.Lot.mPosition", "Sims3.Gameplay.Objects.Vehicles.CarOwnable.mGetInChirpSoundPosition", "Sims3.Gameplay.Pools.SkatableTerrain.mCornerVectors[]",
            "Sims3.Gameplay.Pools.SkatableTerrain.mInnerRouteVerts[][]", "Sims3.Gameplay.Core.Lot.mWorldToLotTransform", "Sims3.Gameplay.Objects.Environment.SwingSet.mBuildBuyForward",
            "Sims3.Gameplay.Objects.HobbiesSkills.BandInstrument.mInstrumentFwd", "Sims3.Gameplay.Objects.HobbiesSkills.BandInstrument.mInstrumentPos",
            "Sims3.Gameplay.CAS.CASFairyData.mWingColor", "Sims3.Gameplay.ActorSystems.PetManager.FavoriteSleepingSpotPosition",
            "Sims3.Gameplay.ThoughtBalloons.ThoughtBalloonManager+BalloonData.mOffset", "Sims3.Gameplay.Core.DynamicRegionBase.mFootprintPosition",
            "Sims3.Gameplay.Core.Lot.mBestRouteIntoLotLocation",
            // AtlasPondSet 12-04 (§8.8.41)
            "Sims3.Gameplay.Core.DynamicSimFootprint.mDynamicTurnHelperFootprintVertices[]", "Sims3.Gameplay.Core.DynamicSimFootprint.mDynamicFootprintVertices[]",
            "Sims3.UI.ScenePickArgs.mDisplayPos", "Sims3.UI.ScenePickArgs.mWorldPos", "Sims3.Gameplay.Careers.CareerSelectionModel.mPrevPosition",
            "Sims3.Gameplay.Objects.SnowWaterFight+PlayWith+Definition.mHitPosition", "Sims3.SimIFace.GameObjectHit.mPoint" };
        Atlas.RebaseWalk tbl = new Atlas.RebaseWalk();
        int missing = 0, refuse = 0; foreach (string key in live) { Atlas.RebaseWalk.Kind kk; if (!tbl.Table.TryGetValue(key, out kk)) { missing++; Console.WriteLine("unclassified live key " + key); } else if (kk == Atlas.RebaseWalk.Kind.Refuse) refuse++; }
        Chk(missing == 0 && refuse == 0, "table: all " + live.Length + " live keys classified, none refuse");
        Chk(tbl.Table["Sims3.Gameplay.Core.Lot.mWorldToLotTransform"] == Atlas.RebaseWalk.Kind.Derived && tbl.Table["ScriptCore.VisualEffect.mPos (mParentId set)"] == Atlas.RebaseWalk.Kind.Leave,
            "table: the inverse lot transform is derived; a parented effect's mPos is leave");
        // +d then -d returns every value bit for bit, for every shift value a 2048 m window can hold at the 32 m step
        // (every float in [0, 2048) at a coarse stride plus every binade edge); a value the step cannot move exactly is
        // skipped by the walk (Exact), so only exact ones are asserted
        int exactN = 0, back = 0;
        for (int i = 0; i < 2048 * 64; i++)
            foreach (float v0 in new float[] { i / 64f, i / 64f + 1f / 1024f, (float)Math.Pow(2, i % 12) })
                foreach (int d in new int[] { 32, -32, 256, -2048, 4096 })
                {
                    float a1 = (float)(v0 + d); float b1 = (float)(a1 - d);
                    bool ex = (double)a1 == (double)v0 + d && b1 == v0;
                    if (!ex) continue;
                    exactN++; if (BitConverter.ToInt32(BitConverter.GetBytes(b1), 0) == BitConverter.ToInt32(BitConverter.GetBytes(v0), 0)) back++;
                }
        Chk(exactN > 100000 && back == exactN, "shift: +d then -d bit-exact for " + exactN + " exact values");

        // derived and unless rows in a walk: derived never moves, an unparented effect shifts, a parented one is left
        Fake.Effect e1 = new Fake.Effect(), e2 = new Fake.Effect(); e1.mPos = new Sims3.SimIFace.Vector3(100, 0, 100); e2.mPos = new Sims3.SimIFace.Vector3(110, 0, 110); e2.mParentId.mValue = 7;
        Fake.LotLike lot = new Fake.LotLike(); lot.mInv.pos.x = 120; lot.mInv.pos.z = 120;
        Atlas.RebaseWalk u = New(2, 32);
        u.AddRow("shift Fake.Effect.mPos unless mParentId"); u.AddRow("derived Fake.LotLike.mInv");
        u.Run(new object[] { e1, e2, lot }, null, null);
        Chk(u.Rows.ContainsKey("Fake.Effect.mPos") && u.Rows["Fake.Effect.mPos"].Hits == 1 && u.Rows["Fake.Effect.mPos"].Kind == Atlas.RebaseWalk.Kind.Shift
            && u.Rows.ContainsKey("Fake.Effect.mPos (mParentId set)") && u.Rows["Fake.Effect.mPos (mParentId set)"].Kind == Atlas.RebaseWalk.Kind.Leave,
            "unless: unparented effect is a shift hit, parented one a leave hit");
        Chk(u.Moved == 1 && u.Mismatches == 0 && e1.mPos.x == 100 && lot.mInv.pos.x == 120 && u.Count(Atlas.RebaseWalk.Kind.Derived) == 1, "derived: counted, never moved; round trip exact (" + u.Line() + ")");
        Atlas.RebaseWalk u1 = New(0, 32); u1.Record = true; u1.AddRow("shift Fake.Effect.mPos unless mParentId"); u1.AddRow("derived Fake.LotLike.mInv");
        u1.Run(new object[] { e1, e2, lot }, null, null);
        Chk(u1.Block() == null && u1.Validate() && u1.Apply() == 1 && e1.mPos.x == 132 && e2.mPos.x == 110 && lot.mInv.pos.x == 120, "one-way: only the unparented effect moves; derived and parented do not block");

        Sentinels();
        Registry();
        Console.WriteLine("rebasewalk selftest: " + (sFails == 0 ? "PASS" : "FAIL") + " (" + sChecks + " checks, " + sFails + " failed)");
        return sFails == 0 ? 0 : 1;
    }
}
