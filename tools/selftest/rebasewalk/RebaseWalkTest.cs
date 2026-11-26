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
    public class Closure { public static Action Make(Vector3 v, List<string> sink) { return delegate { sink.Add(v.x.ToString()); }; } }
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

    static int Main()
    {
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

        Console.WriteLine("rebasewalk selftest: " + (sFails == 0 ? "PASS" : "FAIL") + " (" + sChecks + " checks, " + sFails + " failed)");
        return sFails == 0 ? 0 : 1;
    }
}
