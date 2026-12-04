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
    public class Holder { public Vector3 mPos; public Vector3 mFar; public Holder mNext; public List<Vector3> mPath = new List<Vector3>(); public Vector3[] mArr; public Wrap mWrap; public object mBoxed; public Action mDone; public Matrix44 mMat; public void Touch() { } }
    public struct Wrap { public int mId; public Vector3 mAt; }
    public class Keyed { public Dictionary<Vector3, int> mByPos = new Dictionary<Vector3, int>(); }
    public class Fire { public Dictionary<Vector3, Vector3> mPossible = new Dictionary<Vector3, Vector3>(); }
    public class Routable { public Dictionary<Vector3, bool> mCache = new Dictionary<Vector3, bool>(); }
    public class SetHolder { public HashSet<Vector3> mSet = new HashSet<Vector3>(); }
    public class NoInit { public static Holder sHolder; public static Vector3 sPoint; }
    public class WithInit { public static Vector3 sPoint = new Vector3(5, 0, 5); public static Holder sHolder = new Holder(); }
    public struct Guid { public ulong mValue; }
    public class Effect { public Vector3 mPos; public Guid mParentId; }
    public class LotLike { public Matrix44 mInv; }
    public class Closure { public static Action Make(Vector3 v, List<string> sink) { return delegate { sink.Add(v.x.ToString()); }; } }
    // §8.8.29 registry metadata: position-free types, a polymorphic field, an object field, generic boxes
    public sealed class Leaf { public int mX; public Leaf mNext; }
    // §8.8.45 statics behind type initializers: each initializer leaves a mark, so the test sees whether the walk ran it
    public static class InitLog { public static bool LateRan, Late2Ran, RanRan, PosFreeRan; }
    public class LateInit { public static Holder sHolder; public static Vector3 sPoint; public static int sCount;
        static LateInit() { InitLog.LateRan = true; sPoint = new Vector3(150, 0, 150); sHolder = new Holder(); sHolder.mPos = new Vector3(160, 0, 160); sCount = 1; } }
    public class LateInit2 { public static Vector3 sPoint; static LateInit2() { InitLog.Late2Ran = true; sPoint = new Vector3(180, 0, 180); } }
    public class RanInit { public static Vector3 sPoint; static RanInit() { InitLog.RanRan = true; sPoint = new Vector3(170, 0, 170); } }
    public class PosFreeInit { public static Leaf sLeaf; public static int[] sIds; public static string sName; static PosFreeInit() { InitLog.PosFreeRan = true; sLeaf = new Leaf(); sIds = new int[3]; sName = "x"; } }
    public class Plain { public int mN; public string mS; public int[] mA; public Leaf mLeaf; public Leaf[] mLeaves; }
    public class Base { public int mId; }
    public class Derived : Base { public Vector3 mAt; }
    public class HasBase { public Base mB; }
    public class Bag { public object mItem; }
    public class Box<T> { public T mV; }
    public class Late { public Box<Base> mBox; }
    // §8.8.39 delta: a lean node for the 1M-object synthetic heap
    public class Node { public Vector3 mPos; public Node mNext; public Leaf mLeaf; }
    public class BigArr { public Vector3[] mPts; }
    // §8.8.41 sentinels: a tagged hit struct (GameObjectHit / ScenePickArgs shape), a zero-unset field, a family-named field
    public enum HitType { None, Obj }
    public struct Hit { public HitType mType; public Vector3 mPoint; }
    public class HitHolder { public Hit mHit; public Vector3 mPrev; public Vector3 mFacingDirection; public Vector3 mOther; public Vector3[] mPts; }
    // §8.8.47 RdDirty: a static that is re-pointed after the census (no type initializer)
    // §8.8.51 known cases 12-04: constants, offset family, leaves
    public class KcConst { public static readonly Vector3 kConst = new Vector3(5, 0, 5); public static Vector3 sMutable = new Vector3(6, 0, 6); }
    public class KcLeaf { public int mA; public string mS; }
    public class KcHolder { public Vector3 mSlotOffset; public Vector3[] mBackOffsets; public KcLeaf mLeaf; public float[] mF; public int[] mInts; public string[] mNames; public Vector3 mPos; }
    public class LateStatic { public static Holder sHolder; public static Vector3 sPoint; }
}

static class RebaseWalkTest
{
    static int sChecks, sFails;
    static void Chk(bool ok, string what) { sChecks++; if (!ok) { sFails++; Console.WriteLine("FAIL " + what); } }

    // G-690: the hub's wait on yielded script tasks (TaskLocalsCore): ceilings per scope, runs of hits, the whole-wait cap
    static void TaskLocals()
    {
        long s = 1000000L; Atlas.TaskLocalsCore c = new Atlas.TaskLocalsCore(0);
        uint[] st = { 0x100, 0x200 }; int[] sc = { Atlas.TaskLocalsCore.kHousehold, Atlas.TaskLocalsCore.kNpc }; bool[] nw = new bool[2];
        Chk(c.Step(st, sc, 2, 0, nw) == null && nw[0] && nw[1], "task locals: first scan waits, both tasks new");
        Chk(c.Step(st, sc, 2, s, nw) == null && !nw[0] && !nw[1], "task locals: 1 s later still waiting, nothing new to log");
        string v = c.Step(st, sc, 2, 2 * s, nw);
        Chk(v != null && v.Contains("0x00000200") && v.Contains("npc"), "task locals: npc task vetoes at 2 s (" + v + ")");
        c = new Atlas.TaskLocalsCore(0);
        uint[] h = { 0x100 }; int[] hs = { Atlas.TaskLocalsCore.kHousehold }; bool[] hn = new bool[1];
        Chk(c.Step(h, hs, 1, 0, hn) == null && c.Step(h, hs, 1, 9 * s, hn) == null, "task locals: household task waits up to 10 s");
        v = c.Step(h, hs, 1, 10 * s, hn);
        Chk(v != null && v.Contains("household"), "task locals: household task vetoes at 10 s");
        c = new Atlas.TaskLocalsCore(0);
        Chk(c.Step(st, sc, 2, 0, nw) == null && c.Step(st, sc, 0, s, nw) == null && c.Step(st, sc, 2, 2 * s, nw) == null && nw[1], "task locals: a task that stepped past starts a new run (new, timer from 0)");
        c = new Atlas.TaskLocalsCore(0);
        Chk(c.Step(h, hs, 1, 0, hn) == null, "task locals: whole wait starts");
        uint[] h2 = { 0x300 };
        for (int i = 1; i < 10; i++) c.Step(i % 2 == 0 ? h : h2, hs, 1, i * s, hn);
        v = c.Step(h2, hs, 1, 10 * s, hn);
        Chk(v != null && v.StartsWith("no clean scan"), "task locals: tasks taking turns: the whole wait vetoes at 10 s (" + v + ")");
        string line = Atlas.TaskLocalsCore.WaitLine(0x0ABC1230, 0x00000000DEADBEEFUL, "household", 2, "Run", 0x1C, 100.5f, 5f, 200.25f, 3, "local 7 type 0x15");
        Chk(line == "hub: waiting: task locals: task 0x0ABC1230 owner 0x00000000DEADBEEF scope household, frame depth 2, method Run, cell +0x1C, values (100.5, 5, 200.25), hits 3, unknown layout: local 7 type 0x15; checked again every tick",
            "task locals: wait line (" + line + ")");
        Chk(new System.Text.RegularExpressions.Regex(@"hub: waiting: task locals: task 0x[0-9A-F]{8} owner 0x[0-9A-F]{16} scope (household|npc|unknown), frame depth \d+, method \S+, cell \+0x[0-9A-F]+, values \(.*\), hits \d+, unknown layout: .+; checked").IsMatch(line), "task locals: wait line regex");
    }

    // G-689: position-keyed collections are re-keyed in the slide tick, exactly, keeping entry order
    static Sims3.SimIFace.Vector3 V(float x, float z) { return new Sims3.SimIFace.Vector3(x, 1.5f, z); }
    static string Order<TV>(Dictionary<Sims3.SimIFace.Vector3, TV> d) { string s = ""; foreach (KeyValuePair<Sims3.SimIFace.Vector3, TV> e in d) s += e.Key.x + "," + e.Key.z + "=" + e.Value + ";"; return s; }
    static void Rekey()
    {
        // FireFightingJob.mPossiblePlacementPositions-like: Dictionary<Vector3, Vector3>, a removed entry leaves a hole that the next Add refills
        Fake.Fire fire = new Fake.Fire();
        fire.mPossible[V(100, 100)] = V(0.5f, 0); fire.mPossible[V(200, 300)] = V(1, 0); fire.mPossible[V(300, 300)] = V(0, 1);
        fire.mPossible[V(5000, 5000)] = V(0, -1);   // outside the window: left
        fire.mPossible.Remove(V(200, 300)); fire.mPossible[V(400.25f, 120)] = V(-1, 0);
        string before = Order(fire.mPossible);
        // Sim.IsPointSafelyRoutable.mRoutableCache-like: Dictionary<Vector3, bool> held by a nested class; HashSet<Vector3>
        Fake.Routable rc = new Fake.Routable(); rc.mCache[V(150, 150)] = false; rc.mCache[V(160, 150)] = false;
        Fake.SetHolder hs = new Fake.SetHolder(); hs.mSet.Add(V(500, 500)); hs.mSet.Add(V(10, 10));
        object[] roots = { fire, rc, hs };
        Atlas.RebaseWalk pre = New(0, 32); pre.Record = true;
        foreach (string key in new string[] { "Fake.Fire.mPossible[]", "Fake.Routable.mCache[]", "Fake.SetHolder.mSet[]" }) pre.Table[key] = Atlas.RebaseWalk.Kind.Leave;
        pre.Run(roots, null, null);
        Chk(pre.Count(Atlas.RebaseWalk.Kind.Rekey) == 6 && pre.RekeyCollections == 3 && pre.RekeyRecorded == 6 && pre.Count(Atlas.RebaseWalk.Kind.Refuse) == 0,
            "rekey: 6 in-window keys in 3 collections (dictionary, nested cache, hash set), none refuse (" + pre.Line() + ")");
        Chk(pre.Block() == null, "rekey: a position-keyed collection does not block a one-way slide (" + pre.Block() + ")");
        Chk(Order(fire.mPossible) == before, "rekey: the census writes nothing");
        Chk(pre.Validate(), "rekey: validate passes on an unchanged heap");
        pre.Apply();
        string want = before.Replace("100,100=", "132,100=").Replace("300,300=", "332,300=").Replace("400.25,120=", "432.25,120=");
        Chk(pre.Rekeyed == 6 && pre.Errors == 0 && Order(fire.mPossible) == want, "rekey: keys moved by the step, values and entry order kept, hole order too (" + Order(fire.mPossible) + ")");
        Chk(fire.mPossible.ContainsKey(V(132, 100)) && !fire.mPossible.ContainsKey(V(100, 100)) && fire.mPossible[V(432.25f, 120)].x == -1 && fire.mPossible.ContainsKey(V(5000, 5000)),
            "rekey: the new key hashes and finds its value, the old key is gone, the outside key stays");
        Chk(rc.mCache.ContainsKey(V(182, 150)) && rc.mCache.ContainsKey(V(192, 150)) && rc.mCache.Count == 2, "rekey: the nested routable cache is re-keyed, not cleared (its count limit stays as vanilla)");
        Chk(hs.mSet.Contains(V(532, 500)) && !hs.mSet.Contains(V(500, 500)) && hs.mSet.Contains(V(10, 10)), "rekey: a HashSet element is re-keyed; a key outside the window stays");

        // round trip (mode 2): +d and back at once, every key bit for bit, same order
        before = Order(fire.mPossible);
        Atlas.RebaseWalk t = New(2, 32); t.Run(roots, null, null);
        Chk(t.Rekeyed == 6 && t.Mismatches == 0 && Order(fire.mPossible) == before && rc.mCache.ContainsKey(V(182, 150)), "rekey: round trip bit-exact, order kept (" + t.Line() + ")");

        // the heap changed after the census: Validate fails; Delta's Refresh takes the new key set
        Atlas.RebaseWalk ch = New(0, 32); ch.Record = true; ch.KeepRoots = true; ch.Run(roots, null, null);
        rc.mCache[V(170, 150)] = false;
        Chk(!ch.Validate(), "rekey: a key added after the census fails Validate");
        ch.Delta(new List<object>(roots), null, -1);
        Chk(ch.Block() == null && ch.RekeyRecorded == 7 && ch.Validate(), "rekey: Delta re-reads the collection (7 keys now)");
        rc.mCache[V(2040, 150)] = false;
        ch.Delta(new List<object>(roots), null, -1);
        Chk(ch.Block() != null && ch.Block().Contains("dropped column"), "rekey: a key added into the dropped column after the census blocks (" + ch.Block() + ")");
        rc.mCache.Remove(V(2040, 150)); rc.mCache.Remove(V(170, 150));

        // a key shifted onto an existing key outside the window: put back as it was, an error (never a silent merge)
        Fake.Routable col = new Fake.Routable(); col.mCache[V(2040, 150)] = true; col.mCache[V(2072, 150)] = false;
        Atlas.RebaseWalk cw = New(0, 32); cw.Record = true; cw.Run(new object[] { col }, null, null);
        cw.Apply();
        Chk(cw.Errors == 1 && col.mCache[V(2040, 150)] && !col.mCache[V(2072, 150)] && col.mCache.Count == 2, "rekey: a collision after the shift restores the collection and counts an error");

        // Route.AddDestinationLocationCallbacks-like: 20 m cell keys, a step that is a multiple of 20 moves each cell once;
        // another step covers two cells per axis (widened); a target from two sources has each delegate once
        Dictionary<Sims3.SimIFace.Vector3, Action> cells = new Dictionary<Sims3.SimIFace.Vector3, Action>();
        int calls = 0; Action cb = delegate { calls++; };
        cells[new Sims3.SimIFace.Vector3(10, 0, 10)] = cb; cells[new Sims3.SimIFace.Vector3(11, 0, 10)] = cb; cells[new Sims3.SimIFace.Vector3(500, 0, 10)] = cb;
        int wid; int n = Atlas.RebaseWalk.RekeyCells(cells, 64, 2048, 64, 2048, 40, 0, out wid);
        Chk(n == 2 && wid == 0 && cells.ContainsKey(new Sims3.SimIFace.Vector3(12, 0, 10)) && cells.ContainsKey(new Sims3.SimIFace.Vector3(13, 0, 10)) && cells.ContainsKey(new Sims3.SimIFace.Vector3(500, 0, 10)) && cells.Count == 3,
            "rekey cells: a step of 40 m moves each in-window cell by 2, exact; a cell outside the window stays");
        n = Atlas.RebaseWalk.RekeyCells(cells, 64, 2048, 64, 2048, 32, 0, out wid);
        cells[new Sims3.SimIFace.Vector3(14, 0, 10)]();
        Chk(n == 2 && wid == 2 && cells.ContainsKey(new Sims3.SimIFace.Vector3(15, 0, 10)) && cells.Count == 4 && calls == 1,
            "rekey cells: a 32 m step covers two cells each (widened 2), the shared cell calls its delegate once");
        Chk(Atlas.RebaseWalk.RekeyCells(null, 64, 2048, 64, 2048, 32, 0, out wid) == 0, "rekey cells: null (vanilla) is a no-op");
    }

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

    // §8.8.29 RdRegistry: the registry walk (type metadata: roots, statics, fields and arrays that can lead to a position)
    // sees the same rows, counts and records as the full walk on any heap, on far fewer objects
    static Atlas.RebaseWalk Reg(int mode, bool registry, List<object> roots, List<Type> statics, bool record)
    {
        Atlas.RebaseWalk w = New(mode, 32); w.Record = record; w.AddRow("shift Fake.Holder.mPos"); w.AddRow("shift Fake.Effect.mPos unless mParentId");
        w.AddRow("shift Fake.Derived.mAt");
        if (registry) { w.Prune = true; w.Run(Atlas.RebaseWalk.RegistryRoots(roots), null, Atlas.RebaseWalk.RegistryStatics(statics)); }
        else w.Run(roots, null, statics);
        return w;
    }
    // §8.8.45 a fake native StaticInit: the init bit is the mark each fake initializer leaves; the watch is a list
    static readonly List<System.Reflection.FieldInfo> sWatch = new List<System.Reflection.FieldInfo>();
    static int FakeInit(int op, System.Reflection.FieldInfo f, int i)
    {
        if (op == 0)
        {
            Type t = f.DeclaringType;
            if (t == typeof(Fake.LateInit)) return Fake.InitLog.LateRan ? 1 : 0;
            if (t == typeof(Fake.LateInit2)) return Fake.InitLog.Late2Ran ? 1 : 0;
            if (t == typeof(Fake.RanInit)) return Fake.InitLog.RanRan ? 1 : 0;
            if (t == typeof(Fake.PosFreeInit)) return Fake.InitLog.PosFreeRan ? 1 : 0;
            return -1;
        }
        if (op == 1) { sWatch.Clear(); return 0; }
        if (op == 2) { sWatch.Add(f); return sWatch.Count - 1; }
        for (int k = Math.Max(i, 0); k < sWatch.Count; k++) if (FakeInit(0, sWatch[k], 0) != 0) return k;
        return -1;
    }

    static void StaticInits()
    {
        System.Runtime.CompilerServices.RuntimeHelpers.RunClassConstructor(typeof(Fake.RanInit).TypeHandle);
        Type[] st = { typeof(Fake.PosFreeInit), typeof(Fake.RanInit), typeof(Fake.LateInit), typeof(Fake.LateInit2) };
        string[] rows = { "shift Fake.RanInit.sPoint", "shift Fake.LateInit.sPoint", "shift Fake.LateInit2.sPoint", "shift Fake.Holder.mPos" };
        Chk(Atlas.RebaseWalk.CanReach(typeof(Fake.Holder)) && !Atlas.RebaseWalk.CanReach(typeof(Fake.Leaf)) && !Atlas.RebaseWalk.CanReach(typeof(int[]))
            && !Fake.InitLog.PosFreeRan, "statics: a type that cannot hold a position is told by metadata, no initializer run");

        // no reader: as before, every static behind an initializer that can reach a position is unread and refuses
        Atlas.RebaseWalk n = New(0, 32); n.Record = true; foreach (string r in rows) n.AddRow(r);
        n.Run(new object[0], null, st);
        Chk(n.UnreadFields == 4 && n.UnreadTypes == 3 && n.SkippedStatics == 2 && n.Block() != null && n.Block().StartsWith("statics behind type initializers not read"),
            "statics: no reader = unread, refused; the position-free type skipped (" + n.Line() + ")");

        // the census with the reader: skipped by type, ran = read, not run = uninitialized; unread 0
        Atlas.RebaseWalk w = New(0, 32); w.Record = true; w.Init = FakeInit; foreach (string r in rows) w.AddRow(r);
        w.Run(new object[0], null, st);
        Chk(w.UnreadFields == 0 && w.SkippedStatics == 2 && w.UninitFields == 3 && w.UninitTypes == 2 && w.Rows.ContainsKey("Fake.RanInit.sPoint") && w.Recorded == 1,
            "statics: census unread 0 (skipped 2 by type, read 1 that ran, uninitialized 3 in 2 types): " + w.Line());
        Chk(!Fake.InitLog.LateRan && !Fake.InitLog.Late2Ran && !Fake.InitLog.PosFreeRan, "statics: the census ran no type initializer");
        Chk(w.Block() == null, "statics: nothing unread blocks the slide");
        Chk(w.Watch() && w.Watched == 2 && w.Inits() == 0, "statics: the uninitialized types are watched; nothing ran since");

        // a type initializer runs after the census (a later tick): read in the slide tick, recorded and moved by the step
        System.Runtime.CompilerServices.RuntimeHelpers.RunClassConstructor(typeof(Fake.LateInit).TypeHandle);
        Chk(w.Inits() == 1 && w.LateInits == 1 && w.Recorded == 3 && w.Block() == null && w.Rows.ContainsKey("Fake.LateInit.sPoint") && w.Rows.ContainsKey("Fake.Holder.mPos"),
            "statics: an initializer run since the census is read before the slide (" + w.Line() + ")");
        Chk(w.Validate() && w.Apply() == 3 && Fake.LateInit.sPoint.x == 182 && Fake.LateInit.sHolder.mPos.x == 192 && Fake.RanInit.sPoint.x == 202, "statics: its positions move with the slide");
        Chk(w.Inits() == 0, "statics: read once");

        // one that runs inside the slide is listed afterwards (the race guard)
        System.Runtime.CompilerServices.RuntimeHelpers.RunClassConstructor(typeof(Fake.LateInit2).TypeHandle);
        List<Type> late = w.InitsLate();
        Chk(late.Count == 1 && late[0] == typeof(Fake.LateInit2) && w.InitsLate().Count == 0, "statics: an initializer run inside the slide is listed once");

        // an unknown state (no answer for the type) stays unread and refuses
        Atlas.RebaseWalk u = New(0, 32); u.Init = delegate(int op, System.Reflection.FieldInfo f, int i) { return -1; };
        u.Run(new object[0], null, new Type[] { typeof(Fake.RanInit) });
        Chk(u.UnreadFields == 1 && u.Block() != null, "statics: an unknown init state is unread (refuses)");
        // a watch that fails refuses
        Atlas.RebaseWalk v = New(0, 32); v.Init = delegate(int op, System.Reflection.FieldInfo f, int i) { return op == 0 ? 0 : op == 2 ? -1 : 0; };
        v.Run(new object[0], null, new Type[] { typeof(Fake.WithInit) });
        Chk(v.UninitFields == 2 && !v.Watch() && v.Block() != null && v.Block().Contains("not watched"), "statics: a watch that fails refuses");
    }

    static void Registry()
    {
        Chk(!Atlas.RebaseWalk.CanReach(typeof(Fake.Leaf)) && !Atlas.RebaseWalk.CanReach(typeof(Fake.Leaf[])) && !Atlas.RebaseWalk.CanReach(typeof(Fake.Plain))
            && !Atlas.RebaseWalk.CanReach(typeof(Fake.Closure)) && !Atlas.RebaseWalk.CanReach(typeof(Fake.Box<int>)), "registry: position-free types cannot reach (sealed, arrays, closed generics)");
        Chk(Atlas.RebaseWalk.CanReach(typeof(Fake.Base)) && Atlas.RebaseWalk.CanReach(typeof(Fake.HasBase)) && Atlas.RebaseWalk.CanReach(typeof(Fake.Bag))
            && Atlas.RebaseWalk.CanReach(typeof(Action)) && Atlas.RebaseWalk.CanReach(typeof(Fake.Box<Fake.Base>)) && Atlas.RebaseWalk.CanReach(typeof(IList<int>))
            && Atlas.RebaseWalk.CanReach(typeof(Sims3.SimIFace.Vector3?)), "registry: a subtype with a position, object, delegates, generic interfaces and Nullable reach");
        List<object> roots = new List<object>();
        for (int i = 0; i < 2000; i++) { Fake.Plain p = new Fake.Plain(); p.mLeaf = new Fake.Leaf(); p.mA = new int[4]; roots.Add(p); }   // roots with nothing in them
        Fake.Holder deep = new Fake.Holder(); deep.mNext = new Fake.Holder(); deep.mNext.mNext = new Fake.Holder(); deep.mNext.mNext.mPos = new Sims3.SimIFace.Vector3(300, 0, 300);
        roots.Add(deep);
        Fake.Effect fx = new Fake.Effect(); fx.mPos = new Sims3.SimIFace.Vector3(400, 0, 400); roots.Add(fx);
        // roots of types that hold no position now: an object field and a polymorphic field
        Fake.Bag bag = new Fake.Bag(); bag.mItem = new Fake.Leaf(); roots.Add(bag);
        Fake.HasBase hb = new Fake.HasBase(); hb.mB = new Fake.Base(); roots.Add(hb);
        Fake.NoInit.sHolder = new Fake.Holder(); Fake.NoInit.sHolder.mPos = new Sims3.SimIFace.Vector3(500, 0, 500);
        List<Type> statics = new List<Type>(); statics.Add(typeof(Fake.NoInit)); statics.Add(typeof(Fake.Closure)); statics.Add(typeof(Fake.WithInit));
        Atlas.RebaseWalk full = Reg(0, false, roots, statics, true), reg = Reg(0, true, roots, statics, true);
        Chk(Atlas.RebaseWalk.Diff(full, reg) == null, "registry: equals the full walk (" + Atlas.RebaseWalk.Diff(full, reg) + ")");
        Chk(reg.Objects * 10 < full.Objects && reg.Recorded == 3 && reg.UnreadFields == full.UnreadFields && reg.UnreadFields > 0, "registry: " + reg.Objects + " objects against " + full.Objects + ", 3 recorded, unread statics kept");
        Chk(Atlas.RebaseWalk.RegistryRoots(roots).Count == 4 && Atlas.RebaseWalk.RegistryStatics(statics).Count == 2, "registry: position-free roots and static types skipped");
        // holders created after the first walk under root types that had no hit (object field, base-typed field)
        Fake.Holder late = new Fake.Holder(); late.mPos = new Sims3.SimIFace.Vector3(700, 0, 700); bag.mItem = late;
        Fake.Derived dv = new Fake.Derived(); dv.mAt = new Sims3.SimIFace.Vector3(800, 0, 800); hb.mB = dv;
        // a root of a type never walked before, holding a position two generic hops down
        Fake.Late nl = new Fake.Late(); nl.mBox = new Fake.Box<Fake.Base>(); Fake.Derived dv2 = new Fake.Derived(); dv2.mAt = new Sims3.SimIFace.Vector3(900, 0, 900); nl.mBox.mV = dv2; roots.Add(nl);
        Fake.Keyed nk = new Fake.Keyed(); roots.Add(nk);
        Fake.LotLike lot = new Fake.LotLike(); lot.mInv.pos.x = 600; lot.mInv.pos.z = 600; roots.Add(lot);
        full = Reg(0, false, roots, statics, true); reg = Reg(0, true, roots, statics, true);
        Chk(Atlas.RebaseWalk.Diff(full, reg) == null && reg.Rows.ContainsKey("Fake.LotLike.mInv"), "registry: still equal after new holders and new root types (" + Atlas.RebaseWalk.Diff(full, reg) + ")");
        Chk(reg.Recorded == 6 && reg.Rows["Fake.Holder.mPos"].Hits == 3 && reg.Rows["Fake.Derived.mAt"].Hits == 2, "registry: the holders created later under no-hit root types and under a new type are found (" + reg.Recorded + ")");
        // one-way on the registry record: +d moves every recorded holder, -d brings each back bit for bit
        Chk(reg.Validate() && reg.Apply() == 6 && deep.mNext.mNext.mPos.x == 332 && fx.mPos.x == 432 && Fake.NoInit.sHolder.mPos.x == 532 && late.mPos.x == 732 && dv.mAt.x == 832 && dv2.mAt.x == 932, "registry: one-way +d moves every holder");
        Atlas.RebaseWalk back = New(0, -32); back.Record = true; back.AddRow("shift Fake.Holder.mPos"); back.AddRow("shift Fake.Effect.mPos unless mParentId"); back.AddRow("shift Fake.Derived.mAt");
        back.Prune = true; back.Run(Atlas.RebaseWalk.RegistryRoots(roots), null, Atlas.RebaseWalk.RegistryStatics(statics));
        Chk(back.Apply() == 6 && deep.mNext.mNext.mPos.x == 300 && fx.mPos.x == 400 && Fake.NoInit.sHolder.mPos.x == 500 && late.mPos.x == 700 && dv.mAt.x == 800 && dv2.mAt.x == 900, "registry: -d brings every holder back bit for bit");
        Fake.NoInit.sHolder = null;
        // §8.8.29 item 5: the black layer decision (noBlack, split path, skipMs, last in-window ms)
        Chk(!Atlas.RebaseWalk.UseBlackLayer(true, true, 0, -1) && !Atlas.RebaseWalk.UseBlackLayer(true, true, 33, 500), "black: NoBlackLayer on the normal path shows none, first slide and slow ones too");
        Chk(Atlas.RebaseWalk.UseBlackLayer(true, false, 0, -1) && Atlas.RebaseWalk.UseBlackLayer(true, false, 33, -1) && Atlas.RebaseWalk.UseBlackLayer(true, false, 33, 40), "black: the HoldMain path keeps the black layer with NoBlackLayer");
        Chk(!Atlas.RebaseWalk.UseBlackLayer(true, false, 33, 20) && Atlas.RebaseWalk.UseBlackLayer(false, true, 0, 5) && !Atlas.RebaseWalk.UseBlackLayer(false, true, 33, 20), "black: off = BlackLayerSkipMs as before");
        Parking();
        ParkTileRestore();
        ParkSaveReload();
    }

    // §8.8.31 / §8.8.37 with §8.8.29: an entity the slide parks (dropped column, parked right before the native slide)
    // does not refuse the Rd precheck; its shift holders move with the native side; while parked (outside the window)
    // Rd neither shifts nor refuses it; the parked record comes back inside the window with the steps applied
    // §8.8.41: "if <tag>" rows, zero-unset rows, fixed (world frame) holders and the family rule
    // §8.8.51: every key the known-cases rerun2 logged unclassified is in the table or under a rule; the constant rule,
    // the offset family and leaf skipping, each with its mutation (the rule off gives the old verdict)
    static readonly string[] kKc1204 = {
        "Ts3Fixes.Fixes.sViewers[]", "Ts3Fixes.Fixes.sUsePos", "Ts3Fixes.Fixes.sOwnPosB", "Ts3Fixes.Fixes.sOwnPosA", "Ts3Fixes.Fixes.sDartPos", "Ts3Fixes.Fixes.sCePos",
        "Ts3Fixes.Fixes.sCamTarget", "Ts3Fixes.Fixes.sCamPos", "Ts3Fixes.Fixes+UfLotGeo.m3", "Ts3Fixes.Fixes+UfLotGeo.m2", "Ts3Fixes.Fixes+UfLotGeo.m1", "Ts3Fixes.Fixes+UfLotGeo.m0",
        "Ts3Fixes.Fixes+UfLotGeo.C", "Ts3Fixes.Fixes+UfFill.Start", "Ts3Fixes.Fixes+UfFill.Goal", "Ts3Fixes.Fixes+RlCall.From", "Ts3Fixes.Fixes+LotReq.Target", "Ts3Fixes.Fixes+LotReq.HbPos[]",
        "Ts3Fixes.Fixes+HcBoat.From", "Ts3Fixes.Fixes+EnvRes.At", "Ts3Fixes.Fixes+BcRes.At", "Ts3Agent.Handlers.sSwSpot", "Ts3Agent.Handlers.sSwBinOn", "Ts3Agent.Handlers.sSwBinOff",
        "Ts3Agent.Handlers.sSrGoal", "Ts3Agent.Handlers.sScSamPark", "Ts3Agent.Handlers.sScNpcHome", "Ts3Agent.Handlers.sPrSpot", "Ts3Agent.Handlers.sPrLastPos", "Ts3Agent.Handlers.sIswSpot",
        "Ts3Agent.Handlers.sHbStart", "Ts3Agent.Handlers.sCalibCamTarget", "Ts3Agent.Handlers.sCalibCamPos", "Sims3.Store.Objects.TreeOfProsperity.kFreshFruitFXOffsetTree",
        "Sims3.SimIFace.RoutePlanResult.mDestination", "Sims3.SimIFace.RoutePlanResult.mBlockerLocation", "Sims3.Gameplay.Tutorial.IntroTutorial.mCouchStartPos",
        "Sims3.Gameplay.Objects.Vehicles.BikeRack.kScooterOffset", "Sims3.Gameplay.Objects.Jetpack.mJigStartLocation", "Sims3.Gameplay.Core.PlumbBob+SlotOffset.Offset",
        "Sims3.Gameplay.Core.Camera.mPreviousTarget", "Sims3.Gameplay.Core.Camera.mPreviousPosition", "Sims3.Gameplay.Core.Camera.mLastCutawayFocusPos", "Sims3.Gameplay.CAS.CASLogic.mPosition",
        "Sims3.Gameplay.ActorSystems.MoodManager.kColorForWorstMood", "Sims3.Gameplay.ActorSystems.BuffFrozenSolid+BuffInstancFrozenSolid.mResetPos", "ScriptCore.Route.mPlanStartPoint",
        "ScriptCore.Route.mOriginalStartPoint", "ScriptCore.Route.mDestinationPoint", "ScriptCore.Route.mCurrentStartPoint", "NRaas.OverwatchSpace.Alarms.StuckCheck+StuckSimData.mLastPosition",
        "Ts3Fixes.Fixes+StuckWatchdog+Still.Pos", "Ts3Fixes.Fixes+StuckWatchdog+Seen.Pos", "Ts3Fixes.Fixes+SpotVerdicts.NoSpotNear", "Ts3Fixes.Fixes+SpotVerdicts.LotPos", "Ts3Fixes.Fixes+SflUse.LaneB",
        "Ts3Fixes.Fixes+SflUse.LaneA", "Ts3Fixes.Fixes+SemLot.LotPos", "Ts3Fixes.Fixes+SemLot.Corner2", "Ts3Fixes.Fixes+SemLot.Corner0", "Ts3Fixes.Fixes+NseTrack.Pos",
        "Sims3.SimIFace.Simulator+ObjectInitParameters.mCreateFacing", "Sims3.Gameplay.Situations.PromSituation.kBackdropOffsets[]", "Sims3.Gameplay.Routing.RouteContext.mPrevDestObjPosition",
        "Sims3.Gameplay.Routing.PortalAction.mPortalStartPos", "Sims3.Gameplay.Objects.Entertainment.PhotoBooth.kBackdropOffsets[]", "Sims3.Gameplay.ObjectComponents.PetSurfaceData.mContainmentOffset",
        "Sims3.Gameplay.Interactions.TerrainInteraction.Destination", "Sims3.Gameplay.Core.SocialGroupDiscourageRegion.mPoints[]", "Sims3.Gameplay.Core.LotManager+RunStuckCheckHelper.kDirections[]",
        "Sims3.Gameplay.Core.Camera+PersistedData.mTarget", "Sims3.Gameplay.Core.Camera+PersistedData.mPosition" };
    static int KcInit(int op, System.Reflection.FieldInfo f, int i) { return op == 0 ? 1 : op == 3 ? -1 : 0; }
    static void KnownCases1204()
    {
        Atlas.RebaseWalk t = new Atlas.RebaseWalk(); int missing = 0; string first = null;
        foreach (string k in kKc1204) if (!t.Table.ContainsKey(k)) { missing++; if (first == null) first = k; }
        Chk(kKc1204.Length == 72 && missing == 0, "known cases 12-04: 72 logged keys (plus 6 Vector3 constants) all in the table, missing " + missing + " (first " + first + ")");
        Chk(t.Table["Ts3Fixes.Fixes+BcRes.At"] == Atlas.RebaseWalk.Kind.Shift && t.Table["Ts3Fixes.Fixes+BcRes.At (zero, unset)"] == Atlas.RebaseWalk.Kind.Leave
            && t.Table["Ts3Fixes.Fixes+SpotVerdicts.LotPos"] == Atlas.RebaseWalk.Kind.Leave && t.Table["ScriptCore.Route.mDestinationPoint (zero, unset)"] == Atlas.RebaseWalk.Kind.Leave
            && t.Table["Sims3.Gameplay.Core.Camera.mPreviousPosition"] == Atlas.RebaseWalk.Kind.Shift, "known cases 12-04: own caches shift with zero unset, lot records left, EA route points shift");
        // constant rule: a static readonly in the window is leave (family constant); the mutable static next to it is not
        Atlas.RebaseWalk c = SW(0, -256); c.Init = KcInit; c.Run(new object[0], null, new Type[] { typeof(Fake.KcConst) });
        Atlas.RebaseWalk.Row rc, rm;
        Chk(c.Rows.TryGetValue("Fake.KcConst.kConst", out rc) && rc.Kind == Atlas.RebaseWalk.Kind.Leave && rc.Family == "constant"
            && c.Rows.TryGetValue("Fake.KcConst.sMutable", out rm) && rm.Kind == Atlas.RebaseWalk.Kind.Unclassified,
            "constant rule: static readonly kConst leave (constant), static sMutable unclassified");
        // offset family: a field or array named ...Offset(s) is leave, a plain position is still unclassified
        Fake.KcHolder h = new Fake.KcHolder(); h.mSlotOffset = new Sims3.SimIFace.Vector3(1, 0, 1); h.mBackOffsets = new Sims3.SimIFace.Vector3[] { new Sims3.SimIFace.Vector3(2, 0, 2) };
        h.mPos = new Sims3.SimIFace.Vector3(700, 0, 700); h.mLeaf = new Fake.KcLeaf(); h.mF = new float[100]; h.mInts = new int[50]; h.mNames = new string[] { "a" };
        Atlas.RebaseWalk o = SW(0, -256); o.Run(new object[] { h }, null, null);
        Chk(o.Rows["Fake.KcHolder.mSlotOffset"].Kind == Atlas.RebaseWalk.Kind.Leave && o.Rows["Fake.KcHolder.mSlotOffset"].Family == "offset"
            && o.Rows["Fake.KcHolder.mBackOffsets[]"].Kind == Atlas.RebaseWalk.Kind.Leave && o.Rows["Fake.KcHolder.mPos"].Kind == Atlas.RebaseWalk.Kind.Unclassified,
            "offset family: mSlotOffset and mBackOffsets[] leave, mPos unclassified");
        Chk(Atlas.RebaseWalk.Family("X.kDirections[]") == "direction" && Atlas.RebaseWalk.Family("X.mOffsetTree") == null, "family: Directions plural is a direction, Offset mid-name is not");
        // leaves: the leaf object, its float[], the int[] and the string[] are not entered; rows, hits and the record equal the
        // reference walk (NoLeafSkip, the mutation), which enters all four
        Atlas.RebaseWalk a = SW(0, -256); a.Record = true; a.Run(new object[] { h }, null, null);
        Atlas.RebaseWalk b = SW(0, -256); b.Record = true; b.NoLeafSkip = true; b.Run(new object[] { h }, null, null);
        Chk(a.Leaves == 4 && b.Leaves == 0 && b.Objects - a.Objects == 4 && a.InWindow == b.InWindow && a.Rows.Count == b.Rows.Count && a.Recorded == b.Recorded && a.Line().Replace("objects " + a.Objects, "") == b.Line().Replace("objects " + b.Objects, ""),
            "leaves: 4 not entered (objects " + a.Objects + " vs " + b.Objects + "), same rows and record");
    }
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

    static void Parking()
    {
        Fake.Holder parked = new Fake.Holder(); parked.mPos = new Sims3.SimIFace.Vector3(2040, 0, 300);   // dropped by +32
        Fake.Holder stay = new Fake.Holder(); stay.mPos = new Sims3.SimIFace.Vector3(1000, 0, 300);
        object[] roots = { parked, stay };
        Atlas.RebaseWalk no = New(0, 32); no.Record = true; no.AddRow("shift Fake.Holder.mPos"); no.Run(roots, null, null);
        Chk(no.Block() != null && no.Block().StartsWith("shift positions in the dropped column"), "park: without parking the dropped holder refuses (" + no.Block() + ")");
        Atlas.RebaseWalk w = New(0, 32); w.Record = true; w.AddRow("shift Fake.Holder.mPos");
        w.Parking = delegate(object r) { return r == parked; };
        w.Run(roots, null, null);
        Atlas.RebaseWalk.Row row = w.Rows["Fake.Holder.mPos"];
        Chk(w.Block() == null && row.Parked == 1 && row.Dropped == 0 && w.Recorded == 2, "park: the parked root's dropped holder does not refuse (" + w.Block() + ")");
        Atlas.RebaseWalk reg = New(0, 32); reg.Record = true; reg.AddRow("shift Fake.Holder.mPos"); reg.Parking = w.Parking; reg.Prune = true;
        reg.Run(Atlas.RebaseWalk.RegistryRoots(roots), null, null);
        Chk(Atlas.RebaseWalk.Diff(w, reg) == null, "park: registry walk equal with parking (" + Atlas.RebaseWalk.Diff(w, reg) + ")");
        Chk(w.Validate() && w.Apply() == 2 && parked.mPos.x == 2072 && stay.mPos.x == 1032, "park: its holder moves with the native side (+32, out of the window)");
        List<Atlas.SlideParkCore.Parked> list = new List<Atlas.SlideParkCore.Parked>();
        Atlas.SlideParkCore.Add(list, new Atlas.SlideParkCore.Parked(1, 2040, 0, 300, parked));
        float[] box = { 64, 2048, 64, 2048 };
        Atlas.SlideParkCore.Shift(list, 32, 0);
        Chk(Atlas.SlideParkCore.TakeDue(list, box).Count == 0 && list[0].X == 2072, "park: after the slide the record is outside the window, still parked");
        // the next slide back while parked: Rd sees nothing of it (outside the window), refuses nothing
        Atlas.RebaseWalk back = New(0, -32); back.Record = true; back.AddRow("shift Fake.Holder.mPos"); back.Run(roots, null, null);
        Chk(back.Block() == null && back.Rows["Fake.Holder.mPos"].Hits == 1 && back.Apply() == 1 && parked.mPos.x == 2072 && stay.mPos.x == 1000, "park: while parked Rd neither shifts nor refuses it");
        Atlas.SlideParkCore.Shift(list, -32, 0);
        List<Atlas.SlideParkCore.Parked> due = Atlas.SlideParkCore.TakeDue(list, box);
        Chk(due.Count == 1 && due[0].X == 2040 && due[0].Z == 300 && list.Count == 0, "park: the record comes back inside the window at its position with the steps applied");
    }

    // [Rebase] ParkTileLocal: park, slides with a net step that is not the reverse of the parking step, restore; native and
    // script land exactly on the tile-local record; a live object the parked one points at is never touched
    static Atlas.RebaseWalk Slide(object[] roots, int dx, object parked)
    {
        Atlas.RebaseWalk w = New(0, dx); w.Record = true; w.AddRow("shift Fake.Holder.mPos");
        if (parked != null) w.Parking = delegate(object r) { return r == parked; };
        w.Run(roots, null, null);
        if (w.Block() == null && w.Validate()) w.Apply();
        return w;
    }
    static void ParkTileRestore()
    {
        Fake.Holder live = new Fake.Holder(); live.mPos = new Sims3.SimIFace.Vector3(1000, 0, 300);
        Fake.Holder obj = new Fake.Holder(); obj.mPos = new Sims3.SimIFace.Vector3(2040, 0, 300); obj.mNext = live;
        object[] roots = { live, obj };
        float nativeX = 2040, nativeZ = 300;   // the object's native position (EA's), moved by the native gate only inside the window
        int shift = 0;
        float[] box = { 64, 2048, 64, 2048 };
        List<Atlas.SlideParkCore.Parked> list = new List<Atlas.SlideParkCore.Parked>(), off = new List<Atlas.SlideParkCore.Parked>();
        Atlas.SlideParkCore.Parked rec = new Atlas.SlideParkCore.Parked(1, 2040, 0, 300, obj);
        Atlas.SlideParkCore.ToTile(rec, shift, 0);
        Atlas.SlideParkCore.Add(list, rec);
        Atlas.SlideParkCore.Add(off, new Atlas.SlideParkCore.Parked(2, 2040, 0, 300, obj));
        Chk(rec.Tl && rec.Tx == 0 && rec.Tz == 0 && rec.Lx == 2040 && rec.Lz == 300, "park tile: the record at rest is tile (0, 0) + local (2040, 300)");
        int[] steps = { 32, 64, -128 };   // net -32: not the reverse of the parking step
        bool ok = true;
        for (int k = 0; k < steps.Length; k++)
        {
            int dx = steps[k];
            Atlas.RebaseWalk w = Slide(roots, dx, k == 0 ? obj : null);
            ok &= w.Block() == null;
            if (box[0] <= nativeX && nativeX < box[1]) nativeX += dx;   // the parking slide moves its items with the step
            shift += dx;
            Atlas.SlideParkCore.Shift(list, dx, 0, shift, 0); Atlas.SlideParkCore.Shift(off, dx, 0, shift, 0);
            if (k < steps.Length - 1) ok &= Atlas.SlideParkCore.TakeDue(list, box).Count == 0;
        }
        Chk(ok && obj.mPos.x == 2072 && nativeX == 2072 && live.mPos.x == 968, "park tile: three slides (net -32), none refused; while parked the object stays at its parking-slide position");
        Chk(off[0].X == list[0].X && off[0].Z == list[0].Z, "park tile: switch off (step carried) gives the same record as tile + local");
        List<Atlas.SlideParkCore.Parked> due = Atlas.SlideParkCore.TakeDue(list, box);
        int ddx = 0, ddz = 0;
        Chk(due.Count == 1 && due[0].X == 2008 && Atlas.SlideParkCore.Step(due[0], nativeX, nativeZ, out ddx, out ddz) && ddx == -64 && ddz == 0, "park tile: back inside the window at 2008, step (-64, 0) from the native position");
        // restore: an Rd walk of that one root in its own frame, every other live object skipped, then the native move
        Atlas.RebaseWalk m = new Atlas.RebaseWalk(); m.AddRow("shift Fake.Holder.mPos");
        m.X0 = box[0] - ddx; m.X1 = box[1] - ddx; m.Z0 = box[2] - ddz; m.Z1 = box[3] - ddz; m.Dx = ddx; m.Dz = ddz; m.Mode = 0; m.Record = true;
        List<object> others = new List<object>(roots); others.Remove(obj); m.Skip(others);
        m.Run(new object[] { obj }, null, null);
        int moved = m.Apply(); nativeX = due[0].X; nativeZ = due[0].Z;
        Chk(moved == 1 && obj.mPos.x == 2008 && obj.mPos.z == 300 && nativeX == 2008 && live.mPos.x == 968, "park tile: restored exactly at 2040 + 32 + 64 - 128 = 2008, native and script; the live object untouched");
    }

    // §8.8.29 case 1: an object parked, slides, a save (the record goes through the sidecar as tile + double bits, the
    // object's own position stays where the parking slide left it), a reload at another window shift, a slide back: it
    // comes back exactly on its record, native and script, as the live path would. Also: the tile-local record is exact
    // for every float position (a float local would round where the local needs more bits than the position)
    static void ParkSaveReload()
    {
        Fake.Holder live = new Fake.Holder(); live.mPos = new Sims3.SimIFace.Vector3(1000, 0, 300);
        Fake.Holder obj = new Fake.Holder(); obj.mPos = new Sims3.SimIFace.Vector3(2040.3f, 0, 300.7f); obj.mNext = live;
        object[] roots = { live, obj };
        float[] box = { 64, 2048, 64, 2048 };
        Atlas.SlideParkCore.Parked rec = new Atlas.SlideParkCore.Parked(7, 2040.3f, 0, 300.7f, obj);
        Atlas.SlideParkCore.ToTile(rec, 0, 0);
        Atlas.RebaseWalk w = Slide(roots, 32, obj);   // the parking slide: its items leave with the step
        float nativeX = 2040.3f + 32, nativeZ = 300.7f; int shift = 32;
        Slide(roots, 64, null); shift += 64;           // a slide while parked: neither native nor script moves
        // save: the native side keeps tile, tz and the locals as double bits (RebaseNative.ParkedTile -> sidecar line)
        long bx = BitConverter.DoubleToInt64Bits(rec.Lx), bz = BitConverter.DoubleToInt64Bits(rec.Lz); int tx = rec.Tx, tz = rec.Tz;
        // reload: the sidecar's record placed at the load's window shift; the object stands where the save put it
        Atlas.SlideParkCore.Parked live96 = new Atlas.SlideParkCore.Parked(7, 0, 0, 0, obj), back = new Atlas.SlideParkCore.Parked(7, 0, 0, 0, obj);
        Atlas.SlideParkCore.FromTile(live96, tx, tz, BitConverter.Int64BitsToDouble(bx), BitConverter.Int64BitsToDouble(bz), shift, 0);
        List<Atlas.SlideParkCore.Parked> list = new List<Atlas.SlideParkCore.Parked>(); Atlas.SlideParkCore.Add(list, live96);
        Chk(w.Block() == null && live96.X == (float)(2040.3f + 96.0) && live96.Z == 300.7f && Atlas.SlideParkCore.TakeDue(list, box).Count == 0,
            "park save: reloaded at shift 96 the record is the tile-local one (2040.3 + 96), outside the window: still parked");
        // a reload at another window shift (-32) gives the record the live path has after the same slides
        Atlas.SlideParkCore.FromTile(back, tx, tz, BitConverter.Int64BitsToDouble(bx), BitConverter.Int64BitsToDouble(bz), -32, 0);
        Slide(roots, -128, null); shift -= 128;
        Atlas.SlideParkCore.Shift(list, -128, 0, shift, 0);
        List<Atlas.SlideParkCore.Parked> due = Atlas.SlideParkCore.TakeDue(list, box);
        int ddx = 0, ddz = 0;
        Chk(due.Count == 1 && due[0].X == back.X && due[0].Z == back.Z && Atlas.SlideParkCore.Step(due[0], nativeX, nativeZ, out ddx, out ddz) && ddx == -64 && ddz == 0,
            "park save: after a slide to -32 the record equals a reload at -32; step (-64, 0) from where the save put it, exact");
        Atlas.RebaseWalk m = new Atlas.RebaseWalk(); m.AddRow("shift Fake.Holder.mPos");
        m.X0 = box[0] - ddx; m.X1 = box[1] - ddx; m.Z0 = box[2] - ddz; m.Z1 = box[3] - ddz; m.Dx = ddx; m.Dz = ddz; m.Mode = 0; m.Record = true;
        List<object> others = new List<object>(roots); others.Remove(obj); m.Skip(others);
        m.Run(new object[] { obj }, null, null);
        int moved = m.Apply(); nativeX = due[0].X; nativeZ = due[0].Z;
        Chk(moved == 1 && obj.mPos.x == due[0].X && obj.mPos.x == (float)(2040.3f + 32.0 - 64.0) && obj.mPos.z == 300.7f && nativeX == obj.mPos.x && live.mPos.x == 1000 - 32,
            "park save: back exactly at 2040.3 - 32, native and script; the live object untouched");
        // exactness: positions whose local needs more bits than the position itself (small or negative, far tiles)
        float[] xs = { 0.1f, 3.3f, -0.7f, 100.3f, 2047.9f, -1234.567f, 5000.125f };
        int[] ss = { 0, 32, -96, 4096, -6144 };
        bool exact = true;
        foreach (float x in xs) foreach (int s0 in ss) foreach (int s1 in ss)
        {
            Atlas.SlideParkCore.Parked r = new Atlas.SlideParkCore.Parked(1, x, 0, x, null);
            Atlas.SlideParkCore.ToTile(r, s0, s0);
            Atlas.SlideParkCore.Parked l = new Atlas.SlideParkCore.Parked(1, 0, 0, 0, null);
            Atlas.SlideParkCore.FromTile(l, r.Tx, r.Tz, BitConverter.Int64BitsToDouble(BitConverter.DoubleToInt64Bits(r.Lx)), r.Lz, s1, s1);
            int sx, sz;
            exact &= l.X == (float)((double)x + (s1 - s0)) && Atlas.SlideParkCore.Step(l, x, x, out sx, out sz) && sx == s1 - s0;
        }
        Chk(exact, "park save: tile-local record exact for 7 positions x 25 shift pairs (Step from the parked position exact)");
        Chk(Atlas.SlideParkCore.FollowText(2 | 0 << 8 | 1 << 16 | 1 << 24) == "2 found, 0 there, 1 shapes written, 1 models pending EA's posted move" && Atlas.SlideParkCore.FollowText(-4) == "not read (code -4)",
            "park follow: the restore line's text for the native answer");
    }
    // §8.8.39 RdDelta: census with kept roots, heap changes, then the tick delta; bounded, equal to a fresh walk, +d/-d exact
    static long Us(System.Diagnostics.Stopwatch sw) { return sw.ElapsedTicks * 1000000L / System.Diagnostics.Stopwatch.Frequency; }
    static List<Fake.Node> Chain(int n, ref int seq)
    {
        List<Fake.Node> l = new List<Fake.Node>(); Fake.Node prev = null;
        for (int i = 0; i < n; i++)
        {
            Fake.Node x = new Fake.Node(); x.mLeaf = new Fake.Leaf(); x.mNext = prev; prev = x; l.Add(x);
            if (++seq % 500 == 0) x.mPos = new Sims3.SimIFace.Vector3(100.25f + seq % 1700, 0, 200.5f + seq % 1500);
        }
        return l;
    }
    static int InWin(List<Fake.Node> c) { int n = 0; foreach (Fake.Node x in c) if (x.mPos.x >= 64) n++; return n; }
    static readonly System.Diagnostics.Stopwatch sClk = System.Diagnostics.Stopwatch.StartNew();
    static Atlas.RebaseWalk Census(List<object> roots, int dx, bool keep)
    {
        Atlas.RebaseWalk w = New(0, dx); w.AddRow("shift Fake.Node.mPos"); w.Record = true; w.KeepRoots = keep; w.MaxObjects = 4000000; w.NowUs = delegate { return Us(sClk); };
        w.Run(roots, null, null);
        return w;
    }
    static void DeltaTick()
    {
        int seq = 0;
        List<object> roots = new List<object>(); List<List<Fake.Node>> chains = new List<List<Fake.Node>>();
        for (int i = 0; i < 20000; i++) { List<Fake.Node> c = Chain(25, ref seq); chains.Add(c); roots.Add(c[c.Count - 1]); }
        Atlas.RebaseWalk w = Census(roots, 32, true);
        Chk(w.Objects >= 1000000 && w.Block() == null && w.RootCount == 20000, "delta: census over the 1M-object heap (" + w.Objects + " objects, " + w.Recorded + " recorded, block " + w.Block() + ")");
        // changes after the census: 50 new roots, 100 roots gone, 20 recorded values moved in the window, 5 moved out
        int extra = 0;
        for (int i = 0; i < 100; i++) { extra += InWin(chains[i]); roots.Remove(chains[i][24]); }
        for (int i = 0; i < 50; i++) { List<Fake.Node> c = Chain(25, ref seq); chains.Add(c); roots.Add(c[24]); }
        int moved = 0, outN = 0;
        for (int i = 200; i < chains.Count && (moved < 20 || outN < 5); i++)
            foreach (Fake.Node x in chains[i]) if (x.mPos.x >= 64) { if (moved < 20) { x.mPos.x += 3.5f; moved++; } else if (outN < 5) { x.mPos.x = 5000; outN++; } break; }
        // the tick: delta + apply, timed
        System.Diagnostics.Stopwatch sw = System.Diagnostics.Stopwatch.StartNew();
        int added = w.Delta(roots, null, -1);
        string blk = w.Block();
        Atlas.RebaseWalk fresh = Census(roots, 32, false);   // the full walk on the changed heap (untimed)
        List<string> dk = w.RecordedKeys(), fk = fresh.RecordedKeys();
        HashSet<string> fs = new HashSet<string>(fk); int missing = 0; foreach (string k in fk) if (!dk.Contains(k)) missing++;
        int over = 0; foreach (string k in dk) if (!fs.Contains(k)) over++;
        Chk(added == 50 && w.NewRoots == 50 && w.GoneRoots == 100 && w.Refreshed == 25 && blk == null, "delta: new 50, gone 100, refreshed 25 (" + added + ", " + w.NewRoots + ", " + w.GoneRoots + ", " + w.Refreshed + ", block " + blk + ")");
        Chk(missing == 0 && over == extra, "delta: recorded holders equal the full walk (missing " + missing + ", extra " + over + " = gone roots' " + extra + ")");
        // +d then -d returns every value bit for bit
        Dictionary<Fake.Node, float[]> before = new Dictionary<Fake.Node, float[]>();
        foreach (List<Fake.Node> c in chains) foreach (Fake.Node x in c) before[x] = new float[] { x.mPos.x, x.mPos.z };
        sw.Reset(); sw.Start();
        w.Delta(roots, null, -1);
        int ap = w.Apply();

        long tickUs = Us(sw), shiftUs = tickUs - w.RootCheckUs;
        // the atomic shift (re-read + write of every recorded in-window holder) is the 5 ms budget; the new-root check is
        // reported (O(roots in the window), not O(heap))
        Console.WriteLine("delta tick: shift " + shiftUs + " us, root check " + w.RootCheckUs + " us, holders " + ap);
        Chk(shiftUs <= 5000, "delta: atomic shift of " + ap + " holders under 5 ms on the 1M-object heap: " + shiftUs + " us (root check " + w.RootCheckUs + " us, tick " + tickUs + " us)");
        Atlas.RebaseWalk back = Census(roots, -32, false); back.X0 += 32; back.X1 += 32;
        back = New(0, -32); back.AddRow("shift Fake.Node.mPos"); back.Record = true; back.MaxObjects = 4000000; back.X0 += 32; back.X1 += 32; back.Run(roots, null, null);
        back.Apply();
        int diff = 0, n = 0;
        foreach (List<Fake.Node> c in chains) foreach (Fake.Node x in c)
        {
            if (!roots.Contains(c[24])) continue;
            n++; float[] b0 = before[x];
            if (Bits(x.mPos.x) != Bits(b0[0]) || Bits(x.mPos.z) != Bits(b0[1])) diff++;
        }
        Chk(diff == 0 && n > 0, "delta: +32 then -32 gives every value back bit for bit (" + n + " nodes, " + diff + " differ)");
        // §8.8.42 round trip in the Rd tick: census, delta, RoundTrip; every value as it was, one inexact value skipped
        Atlas.RebaseWalk rt = Census(roots, 32, true);
        Fake.Node odd = null; foreach (List<Fake.Node> c in chains) { if (!roots.Contains(c[24])) continue; foreach (Fake.Node x in c) if (x.mPos.x >= 64) { odd = x; break; } if (odd != null) break; }
        odd.mPos.x = 1000.00006103515625f;   // 1000 + 2^-14 (odd last bit): moved after the census, not exact by 32: Refresh keeps it, RoundTrip skips it
        rt.Delta(roots, null, -1);
        int rtn = rt.RoundTrip(), rtd = 0;
        foreach (List<Fake.Node> c in chains) foreach (Fake.Node x in c) { if (!roots.Contains(c[24]) || x == odd) continue; float[] b0 = before[x]; if (Bits(x.mPos.x) != Bits(b0[0]) || Bits(x.mPos.z) != Bits(b0[1])) rtd++; }
        Chk(rtn == rt.Recorded - 1 && rt.Skipped == 1 && rt.Mismatches == 0 && rtd == 0 && odd.mPos.x == 1000.00006103515625f, "round trip tick: " + rtn + " of " + rt.Recorded + " holders +32 and back bit for bit, skipped " + rt.Skipped + ", differ " + rtd);
        // a census slice stays bounded inside one big array (SV 12-04: one 437 ms slice)
        Fake.BigArr big = new Fake.BigArr(); big.mPts = new Sims3.SimIFace.Vector3[1000000];
        for (int i = 0; i < big.mPts.Length; i++) big.mPts[i] = new Sims3.SimIFace.Vector3(5000, 0, 5000);
        Atlas.RebaseWalk s = New(0, 32); s.BudgetMs = 4; s.Yield = delegate { }; s.MaxTotalMs = 600000;
        System.Diagnostics.Stopwatch c2 = System.Diagnostics.Stopwatch.StartNew(); s.NowUs = delegate { return Us(c2); };
        s.Run(new object[] { big }, null, null);
        Console.WriteLine("slice bound: " + s.Slices + " slices, max " + s.MaxSliceMs + " ms");
        Chk(s.Slices > 1 && s.MaxSliceMs <= 12 && !s.Truncated, "delta: slices bounded inside a 1M-element array (" + s.Slices + " slices, max " + s.MaxSliceMs + " ms, " + s.Ms + " ms)");
    }
    // §8.8.47 RdDirty: a fake write-watch oracle. Each object gets its own page at first sight; Write marks the pages a real
    // store would dirty. Pages written since arm stay in the union (no reset), as the native contract says.
    sealed class FakePages
    {
        sealed class Ref : IEqualityComparer<object> { public new bool Equals(object a, object b) { return ReferenceEquals(a, b); } public int GetHashCode(object o) { return System.Runtime.CompilerServices.RuntimeHelpers.GetHashCode(o); } }
        readonly Dictionary<object, int> mPage = new Dictionary<object, int>(new Ref());
        readonly Dictionary<Type, int> mStatic = new Dictionary<Type, int>();
        readonly SortedDictionary<int, bool> mDirty = new SortedDictionary<int, bool>();
        int mNext = 0x10000;
        public object Unknown;   // ObjSpan 0 for this one
        public int Reads;
        int PageOf(object o) { int p; if (!mPage.TryGetValue(o, out p)) mPage[o] = p = mNext++; return p; }
        public long Span(object o) { if (ReferenceEquals(o, Unknown)) return 0; long p = PageOf(o); return p << 32 | p; }
        public long StaticSpan(Type t) { int p; if (!mStatic.TryGetValue(t, out p)) mStatic[t] = p = mNext++; return (long)p << 32 | (uint)p; }
        public void Write(object o) { mDirty[PageOf(o)] = true; }
        public void WriteStatic(Type t) { StaticSpan(t); mDirty[mStatic[t]] = true; }
        public int[] Read() { Reads++; int[] r = new int[mDirty.Count]; mDirty.Keys.CopyTo(r, 0); return r; }
    }
    static Atlas.RebaseWalk LateWalk(List<object> roots, FakePages pg)
    {
        Atlas.RebaseWalk w = New(0, 32); w.Record = true; w.KeepRoots = pg != null;
        foreach (string r in new string[] { "shift Fake.Holder.mPos", "shift Fake.Holder.mFar", "shift Fake.Holder.mPath[]", "shift Fake.Holder.mArr[]", "shift Fake.Hit.mPoint if mType", "shift Fake.LateStatic.sPoint" }) w.AddRow(r);
        if (pg != null) { w.Span = pg.Span; w.StaticSpanOf = pg.StaticSpan; w.DirtyPages = pg.Read; }
        w.Run(roots, null, new Type[] { typeof(Fake.LateStatic) });
        return w;
    }
    static Sims3.SimIFace.Vector3 V(float x) { return new Sims3.SimIFace.Vector3(x, 0, x); }
    static void LateHolders()
    {
        Fake.LateStatic.sHolder = null; Fake.LateStatic.sPoint = new Sims3.SimIFace.Vector3();
        Fake.Holder a = new Fake.Holder(), b = new Fake.Holder(), c = new Fake.Holder(), d = new Fake.Holder(), e = new Fake.Holder(), u = new Fake.Holder();
        Fake.HitHolder hh = new Fake.HitHolder(); hh.mHit.mPoint = V(300);   // tag None: an unset leave value at the census
        c.mArr = new Sims3.SimIFace.Vector3[4]; d.mFar = V(5000); e.mPos = V(270); u.mPos = V(5000);
        List<object> roots = new List<object>(new object[] { a, b, c, d, e, u, hh });
        FakePages pg = new FakePages(); pg.Unknown = u;
        Atlas.RebaseWalk w = LateWalk(roots, pg);
        int r0 = w.Recorded;
        Chk(r0 == 1 && w.Block() == null, "late: census records only e.mPos (" + r0 + ", block " + w.Block() + ")");
        // after the census: holders attached under visited objects, and the pages those stores dirty
        a.mNext = new Fake.Holder(); a.mNext.mPos = V(200); pg.Write(a);                                     // field set
        b.mPath.Add(V(210)); pg.Write(b.mPath);
        pg.Write(typeof(List<Sims3.SimIFace.Vector3>).GetField("_items", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic).GetValue(b.mPath));   // List.Add
        c.mArr[2] = V(220); pg.Write(c.mArr);                                                                  // array store
        d.mFar = V(230); pg.Write(d);                                                                          // out of the window -> in it
        hh.mHit.mType = Fake.HitType.Obj; pg.Write(hh);                                                        // tag set (if row)
        Fake.LateStatic.sHolder = new Fake.Holder(); Fake.LateStatic.sHolder.mPos = V(240); Fake.LateStatic.sPoint = V(250); pg.WriteStatic(typeof(Fake.LateStatic));   // static re-point
        u.mPos = V(260);                                                                                       // unknown span: no page, re-visited anyway
        pg.Write(e);                                                                                           // (b) a dirty page whose holder is recorded already
        w.Delta(roots, null, -1);
        Atlas.RebaseWalk fresh = LateWalk(roots, null);
        List<string> dk = w.RecordedKeys(), fk = fresh.RecordedKeys();
        bool equal = dk.Count == fk.Count; for (int i = 0; equal && i < dk.Count; i++) equal = dk[i] == fk[i];
        int dup = 0; for (int i = 1; i < dk.Count; i++) if (dk[i] == dk[i - 1]) dup++;
        Chk(w.NewHolders == 8 && w.Recorded == 9 && w.DirtyStatics == 1 && w.UnknownSpan == 1 && w.DirtyOff == null && w.Block() == null,
            "late: dirty pass records the 8 late holders (" + w.DirtyLine() + ", recorded " + w.Recorded + ", block " + w.Block() + ")");
        Chk(equal && fk.Count == 9, "late: RecordedKeys equal a fresh full walk (" + dk.Count + " vs " + fk.Count + ")");
        Chk(dup == 0, "late: a dirty page with an already-recorded holder adds no duplicate (" + dup + " duplicates)");
        Chk(w.Apply() == 9 && w.Errors == 0 && a.mNext.mPos.x == 232 && b.mPath[0].x == 242 && c.mArr[2].x == 252 && d.mFar.x == 262 && hh.mHit.mPoint.x == 332
            && Fake.LateStatic.sHolder.mPos.x == 272 && Fake.LateStatic.sPoint.x == 282 && u.mPos.x == 292 && e.mPos.x == 302,
            "late: Apply shifts every late holder by the step (field, List.Add, array, entered window, tag set, static, unknown span)");
        // a new dropped-column hit after the census still refuses (row counts stay honest for Block)
        Atlas.RebaseWalk w2 = LateWalk(roots, pg = new FakePages());
        a.mNext.mPos = V(2040); pg.Write(a.mNext);
        w2.Delta(roots, null, -1);
        Chk(w2.Block() != null && w2.Block().StartsWith("shift positions in the dropped column"), "late: a holder moved into the dropped column after the census refuses (" + w2.Block() + ")");
        Fake.LateStatic.sHolder = null; Fake.LateStatic.sPoint = new Sims3.SimIFace.Vector3();
    }
    // §8.8.47 RdIdle on a fake sim loop: frame counter, the limiter's idle per iteration (base idle minus the walk's own
    // work in it), 2 us of fake clock per visited object; no work in a tick whose reading had no slack
    static void Idle()
    {
        // the gate alone: own work is added back while the limiter still idled; an iteration with no idle is heavy
        long now = 0; long frame = 0; long[] idleOf = new long[8];
        Atlas.RebaseWalk.IdleGate g = new Atlas.RebaseWalk.IdleGate();
        g.NowUs = delegate { return now; }; g.Sleep = delegate { frame++; now += 100; };
        g.Read = delegate(int i) { return i == 1 ? frame : i == 3 ? idleOf[(int)frame - 1] : 1; };
        idleOf[0] = 1000; idleOf[1] = 1000; idleOf[2] = 0; idleOf[3] = 2000;
        long b0 = g.Next(); now += 3000;   // 3 ms of walk in iteration 1
        long b1 = g.Next();                // reads iteration 1: idle 1000 + own 3000; then 3 ms again in iteration 2, which reads idle 0
        now += 3000;
        long b2 = g.Next();                // iteration 2 idle 0: heavy (waits), iteration 3 idle 2000: own work not added (not the worked iteration)
        Chk(b0 == 750 && b1 == 3750 && g.Waited == 1 && b2 == 1750 && g.Ticks == 3, "idle gate: slack = idle + own work while the limiter idled, heavy tick waits (" + b0 + ", " + b1 + ", " + b2 + ", waited " + g.Waited + ")");
        g.Read = delegate(int i) { return -1; };
        Chk(g.Next() == -1 && g.Lost, "idle gate: a missing reading is a lost signal (fallback)");

        // the walk on a fake loop: light (4 ms base idle), heavy (0), light (6 ms)
        List<object> roots = new List<object>(); for (int i = 0; i < 60000; i++) roots.Add(new Fake.Leaf());
        Atlas.RebaseWalk w = New(0, 32); w.MaxTotalMs = 600000;
        long tick = 0; int it = 0, last = 0; List<int> visits = new List<int>(); List<long> idle = new List<long>();
        Atlas.RebaseWalk.IdleGate ig = new Atlas.RebaseWalk.IdleGate();
        w.NowUs = delegate { return tick + w.Objects * 2L; };
        ig.NowUs = w.NowUs;
        ig.Sleep = delegate
        {
            int v = w.Objects - last; last = w.Objects; visits.Add(v);
            long bas = it < 10 ? 4000 : it < 30 ? 0 : 6000;
            idle.Add(Math.Max(0, bas - v * 2L)); it++; tick += 16000 - v * 2L;
        };
        ig.Read = delegate(int i) { return i == 1 ? it : i == 3 ? (it > 0 ? idle[it - 1] : 0) : 1; };
        w.BudgetMs = 8; w.Yield = delegate { long b = ig.Next(); w.BudgetUs = b < 0 ? 8000 : b; };
        w.Yield();
        w.Run(roots, null, null);
        visits.Add(w.Objects - last);
        int heavyWork = 0, lightIdle = 0, resumed = 0;
        for (int k = 1; k < visits.Count; k++)
        {
            long bas = k - 1 < 10 ? 4000 : k - 1 < 30 ? 0 : 6000;
            if (bas == 0 && visits[k] > 0) heavyWork++;
            if (bas > 0 && k - 1 != 30 && visits[k] == 0) lightIdle++;   // iteration 31 reads 30, the first light one: works
            if (k > 31 && visits[k] > 0) resumed++;
        }
        Console.WriteLine("idle walk: " + w.Objects + " objects in " + visits.Count + " ticks, " + ig.Line(w.Objects));
        Chk(heavyWork == 0 && ig.Waited >= 20, "idle walk: zero visits in every tick after a heavy reading (" + heavyWork + " ticks with work, waited " + ig.Waited + ")");
        Chk(lightIdle == 0 && resumed > 0 && w.Objects == 60000 && !w.Truncated, "idle walk: works every light tick (own work added back), resumes after the heavy run, completes (" + lightIdle + " idle light ticks, " + resumed + " resumed)");
    }
    static int Bits(float f) { return BitConverter.ToInt32(BitConverter.GetBytes(f), 0); }

    // §8.8.48 RdLazy: split NOW / LATER, gate entries, slack order, dirty proof, equality with the atomic Apply
    sealed class LazyHeap
    {
        public Fake.Holder H, S, N, L1, L2, L3, L4;
        public List<object> Roots;
        public Dictionary<object, Atlas.RebaseWalk.Place> Places = new Dictionary<object, Atlas.RebaseWalk.Place>();
        public LazyHeap()
        {
            H = P(100); S = P(110); N = P(120); L1 = P(130); L2 = P(140); L3 = P(150); L4 = P(160);
            H.mNext = S; L3.mNext = S;   // S is reachable from the household Sim and from L3: household first -> NOW
            L1.mNext = L2;               // L1 reaches the root L2: shifting L1 shifts L2 (edge)
            Roots = new List<object>(new object[] { L3, L1, L2, L4, N, H });   // household root last in the list on purpose
            Pl(N, true, false, 10, 0, 1); Pl(L1, false, true, 900, 0, 2); Pl(L2, false, false, 50, 0, 3); Pl(L3, false, false, 500, 0, 4); Pl(L4, false, false, 700, 7, 5);
            Pl(H, false, false, 999, 0, 6);   // Where says far for the household root: it must stay NOW anyway
        }
        static Fake.Holder P(float x) { Fake.Holder h = new Fake.Holder(); h.mPos = V(x); return h; }
        void Pl(object o, bool now, bool vis, float dist, ulong lot, long cell) { Atlas.RebaseWalk.Place p = new Atlas.RebaseWalk.Place(); p.Now = now; p.Visible = vis; p.Dist = dist; p.Lot = lot; p.Cell = cell; Places[o] = p; }
        public Atlas.RebaseWalk.Place Where(object r) { Atlas.RebaseWalk.Place p; return Places.TryGetValue(r, out p) ? p : null; }
        public float[] Xs() { return new float[] { H.mPos.x, S.mPos.x, N.mPos.x, L1.mPos.x, L2.mPos.x, L3.mPos.x, L4.mPos.x }; }
    }
    static Atlas.RebaseWalk LazyWalk(LazyHeap h, bool lazy, FakePages pg, long[] clock)
    {
        Atlas.RebaseWalk w = New(0, 32); w.Record = true; w.KeepRoots = true; w.Lazy = lazy;
        w.AddRow("shift Fake.Holder.mPos");
        if (pg != null) { w.Span = pg.Span; w.StaticSpanOf = pg.StaticSpan; w.DirtyPages = pg.Read; }
        if (clock != null) w.NowUs = delegate { return clock[0] += 1000; };   // every clock read is 1 ms later
        w.Run(h.Roots, delegate(object r) { return ReferenceEquals(r, h.H); }, null);
        return w;
    }
    static bool Shifted(Fake.Holder o, float x) { return o.mPos.x == x + 32; }
    static void LazyShift()
    {
        // equality: NOW in the tick + LATER lazily = the atomic Apply, bit for bit
        LazyHeap a = new LazyHeap(), b = new LazyHeap();
        Atlas.RebaseWalk wa = LazyWalk(a, false, null, null), wb = LazyWalk(b, true, new FakePages(), null);
        List<string> ka = wa.RecordedKeys(), kb = wb.RecordedKeys();
        for (int i = 0; i < ka.Count; i++) ka[i] = ka[i].Substring(ka[i].IndexOf('/'));   // heap identities differ: compare field, index and value
        for (int i = 0; i < kb.Count; i++) kb[i] = kb[i].Substring(kb[i].IndexOf('/'));
        ka.Sort(StringComparer.Ordinal); kb.Sort(StringComparer.Ordinal);
        bool same = ka.Count == kb.Count; for (int i = 0; same && i < ka.Count; i++) same = ka[i] == kb[i];
        wb.Delta(b.Roots, delegate(object r) { return ReferenceEquals(r, b.H); }, -1);
        int later = wb.Split(b.Where);
        Chk(same && ka.Count == 7, "lazy: the lazy census records what the atomic one does (" + kb.Count + " vs " + ka.Count + ")");
        Chk(wb.NowCount == 3 && later == 4 && wb.Pending == 4, "lazy: now = household root, what it reaches first (S), near N; later 4 (now " + wb.NowCount + ", later " + later + ")");
        Chk(!wb.IsPending(b.H) && !wb.IsPending(b.S), "lazy: household roots are always NOW, even when Where calls them far");
        wa.Apply(); wb.Apply();
        Chk(Shifted(b.H, 100) && Shifted(b.S, 110) && Shifted(b.N, 120) && b.L1.mPos.x == 130 && b.L3.mPos.x == 150, "lazy: Apply shifts NOW only in the tick");
        wb.ShiftAll();
        float[] xa = a.Xs(), xb = b.Xs(); bool bits = true; for (int i = 0; i < xa.Length; i++) bits &= BitConverter.ToInt32(BitConverter.GetBytes(xa[i]), 0) == BitConverter.ToInt32(BitConverter.GetBytes(xb[i]), 0);
        Chk(bits && wb.Pending == 0 && wb.Moved == wa.Moved, "lazy: now + lazy later equals the atomic Apply bit for bit (moved " + wb.Moved + " vs " + wa.Moved + ")");

        // slack order: visible first, then nearest to a household Sim; no slack = no shifting
        LazyHeap o = new LazyHeap(); o.L1.mNext = null;   // no edge here: the order alone
        long[] clock = { 0 };
        Atlas.RebaseWalk wo = LazyWalk(o, true, new FakePages(), clock); wo.Split(o.Where); wo.Apply();
        int left = wo.Pending;
        wo.LazyTick(0, 500); wo.LazyTick(400, 500);
        Chk(wo.Pending == left && wo.LazyNoSlackTicks == 2 && o.L1.mPos.x == 130, "lazy: no slack (0, 400 us < 500 us floor): nothing shifted in the tick");
        string seq = "";
        for (int t = 0; t < 4 && wo.Pending > 0; t++)
        {
            wo.LazyTick(1000, 500);
            seq += (Shifted(o.L1, 130) ? "1" : "-") + (Shifted(o.L2, 140) ? "2" : "-") + (Shifted(o.L3, 150) ? "3" : "-") + (Shifted(o.L4, 160) ? "4" : "-") + " ";
        }
        Chk(seq == "1--- 12-- 123- 1234 ", "lazy: slack order visible first, then nearest (" + seq.Trim() + ")");

        // gate entries: every swap entry with a pending root shifts it first; a reader through the swap sees the new value
        LazyHeap g = new LazyHeap();
        Atlas.RebaseWalk wg = LazyWalk(g, true, new FakePages(), null); wg.Split(g.Where); wg.Apply();
        float r1 = FakeSwap(delegate { wg.TouchRoot(g.L1); }, delegate { return g.L1.mNext.mPos.x; });   // interaction / route on L1, reading through it into L2
        float r4 = FakeSwap(delegate { wg.TouchLot(7); }, delegate { return g.L4.mPos.x; });              // page-out check / route end on lot 7
        float r3 = FakeSwap(delegate { wg.TouchCell(4); }, delegate { return g.L3.mPos.x; });             // a route through cell 4
        Chk(r1 == 172 && r4 == 192 && r3 == 182 && wg.Pending == 0 && wg.LazyDemand == 4, "lazy: reads through every fake gate entry see the shifted value (" + r1 + ", " + r4 + ", " + r3 + "; demand " + wg.LazyDemand + ")");

        // dirty proof: a written page shifts its pending root at once (no slack); a value already new or rewritten is left
        LazyHeap d = new LazyHeap(); FakePages pd = new FakePages();
        Atlas.RebaseWalk wd = LazyWalk(d, true, pd, null); wd.Split(d.Where); wd.Apply();
        pd.Write(d.L3); wd.LazyTick(0, 500);
        Chk(Shifted(d.L3, 150) && !wd.IsPending(d.L3) && wd.LazyDirty == 1 && wd.IsPending(d.L4), "lazy: a written page of a pending holder shifts it at once, without slack");
        d.L4.mPos = new Sims3.SimIFace.Vector3(192, 0, 160); d.L2.mPos = V(777); wd.ShiftAll();   // L4: recorded + step (x only)
        Chk(d.L4.mPos.x == 192 && d.L2.mPos.x == 777 && wd.LazyAlready == 1 && wd.LazyRewritten == 1, "lazy: a value already at recorded + step or rewritten after the slide is left as it is (" + wd.LazyLine() + ")");
    }
    static float FakeSwap(Action shiftFirst, Func<float> reader) { shiftFirst(); return reader(); }

    // §8.8.49 touch gate: statics own what they hold, static callbacks make their target NOW, the task and interaction gates
    // shift before the read. Mutation runs: argument "gate".
    public static class GateStatics { public static Fake.Holder sHeld; public static Action sCb; }
    static void LazyGate()
    {
        // a static holds X, which the far root L3 also reaches: X belongs to the static (NOW, shifted in the slide tick)
        LazyHeap h = new LazyHeap(); Fake.Holder x = new Fake.Holder(); x.mPos = V(170); h.L3.mNext = x; GateStatics.sHeld = x;
        GateStatics.sCb = (Action)Delegate.CreateDelegate(typeof(Action), h.L4, typeof(Fake.Holder).GetMethod("Touch"));
        Atlas.RebaseWalk w = New(0, 32); w.Record = true; w.KeepRoots = true; w.Lazy = true; w.AddRow("shift Fake.Holder.mPos");
        w.Run(h.Roots, delegate(object r) { return ReferenceEquals(r, h.H); }, new Type[] { typeof(GateStatics) });
        w.Split(h.Where); w.Apply();
        Chk(x.mPos.x == 202 && w.IsPending(h.L3), "gate: a position a static holds shifts in the slide tick although a far root reaches it (" + x.mPos.x + ")");
        Chk(!w.IsPending(h.L4) && Shifted(h.L4, 160) && w.StaticCallbackRoots == 1, "gate: a far root a static's delegate calls back is NOW (" + w.StaticCallbackRoots + ")");
        // the native task gate calls TouchTask(owner) before the task resumes; a task reading its own holder sees the new value
        float t = FakeSwap(delegate { w.TouchTask(h.L1); }, delegate { return h.L1.mPos.x; });
        // an interaction starting with actor N (now) and target L3 (pending) shifts the target first
        float u = FakeSwap(delegate { w.TouchUse(h.N, h.L3); }, delegate { return h.L3.mPos.x; });
        Chk(t == 162 && u == 182 && w.LazyTask >= 1 && w.LazyUse >= 1, "gate: a task resume and an interaction start each see the shifted value (" + t + ", " + u + ")");
        List<object> pend = w.PendingRoots();
        Chk(!pend.Contains(h.H) && !pend.Contains(h.S) && !pend.Contains(h.L1) && !pend.Contains(h.L3), "gate: the roots pushed to the task gate never include household roots or shifted ones");
        GateStatics.sHeld = null; GateStatics.sCb = null;
    }

    static int Main(string[] args)
    {
        if (args.Length > 0 && args[0] == "bench") return Bench();
        if (args.Length > 0 && args[0] == "gate") { LazyGate(); Console.WriteLine("rebasewalk gate: " + (sFails == 0 ? "PASS" : "FAIL") + " (" + sChecks + " checks, " + sFails + " failed)"); return sFails == 0 ? 0 : 1; }   // §8.8.49 mutation runs
        if (args.Length > 0 && args[0] == "lazy") { LazyShift(); Console.WriteLine("rebasewalk lazy: " + (sFails == 0 ? "PASS" : "FAIL") + " (" + sChecks + " checks, " + sFails + " failed)"); return sFails == 0 ? 0 : 1; }   // §8.8.48 mutation runs
        if (args.Length > 0 && args[0] == "late") { LateHolders(); Idle(); Console.WriteLine("rebasewalk late/idle: " + (sFails == 0 ? "PASS" : "FAIL") + " (" + sChecks + " checks, " + sFails + " failed)"); return sFails == 0 ? 0 : 1; }   // §8.8.47 mutation runs
        DeltaTick();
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
        Chk(keyRow != null && keyRow.Kind == Atlas.RebaseWalk.Kind.Rekey, "walk: a dictionary key position is rekey (G-689)");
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
        KnownCases1204();
        Rekey();
        TaskLocals();
        Registry();
        StaticInits();
        LateHolders();
        LazyShift();
        LazyGate();
        Idle();
        Seen();
        Console.WriteLine("rebasewalk selftest: " + (sFails == 0 ? "PASS" : "FAIL") + " (" + sChecks + " checks, " + sFails + " failed)");
        return sFails == 0 ? 0 : 1;
    }

    // §8.8.54 the visited set: same answers as a reference Dictionary over growth, probing and null values; a walk
    // after a big one starts presized (no growth); the GC counters are read
    static void Seen()
    {
        Atlas.RebaseWalk.SeenMap m = new Atlas.RebaseWalk.SeenMap(0);
        Dictionary<object, object> r = new Dictionary<object, object>();
        List<object> keys = new List<object>();
        for (int i = 0; i < 50000; i++) { object k = new object(); keys.Add(k); object v = (i % 3 == 0) ? null : (object)i; m[k] = v; r[k] = v; }
        bool same = m.Count == r.Count;
        foreach (object k in keys) { object a; same &= m.TryGetValue(k, out a) && Equals(a, r[k]) && m.ContainsKey(k); }
        for (int i = 0; i < 1000; i++) { object a, k = new object(); same &= !m.TryGetValue(k, out a) && a == null && !m.ContainsKey(k); }
        m[keys[7]] = "again"; object g; m.TryGetValue(keys[7], out g);
        Chk(same && m.Count == 50000 && (string)g == "again", "SeenMap: equal to a reference map over growth, misses miss, re-set keeps the count");
        Chk(m.Count * 4L <= m.Capacity * 3L, "SeenMap: load at most 3/4 after growth");
        // presize: a chain of 20000 holders walked once; the next walk's set needs no growth
        Fake.Holder h0 = new Fake.Holder(), hp = h0;
        for (int i = 0; i < 20000; i++) { Fake.Holder n = new Fake.Holder(); hp.mNext = n; hp = n; }
        Atlas.RebaseWalk w1 = new Atlas.RebaseWalk(); w1.X0 = 0; w1.X1 = 2048; w1.Z0 = 0; w1.Z1 = 2048;
        w1.Run(new object[] { h0 }, null, null);
        Atlas.RebaseWalk w2 = new Atlas.RebaseWalk(); w2.X0 = 0; w2.X1 = 2048; w2.Z0 = 0; w2.Z1 = 2048;
        int cap = w2.SeenCapacity;
        w2.Run(new object[] { h0 }, null, null);
        Chk(w1.Objects == w2.Objects && w2.Objects > 20000 && w2.SeenCapacity == cap, "SeenMap: the walk after a big walk starts presized: objects " + w2.Objects + ", capacity " + cap + " -> " + w2.SeenCapacity);
        Chk(w2.Gcs >= 0 && w2.GcSlices >= 0 && w2.MaxSliceNoGcMs >= 0, "GC counters read");
    }
}
