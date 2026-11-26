// Live rebase P3, Rd (docs/022 §8.8.12, docs/038 §1.4 R-4): a bounded walk of the managed heap from roots, for every
// script-held position the P2 walk (Vector3 fields of live GameObjects) could not see: interactions, situations,
// closures, collections, structs and statics. No game type is named here (positions are found by type name), so the
// offline self-check (tools/selftest/rebasewalk) runs it on fake types.
//
// Roots: the objects the caller passes (live GameObjects), then the statics of the types it passes. A static of a type
// with a type initializer is not read (reading it runs the initializer): it is counted as unread and keeps one-way
// slides refused. From a root the walk follows every reference field, array element, delegate target and boxed value;
// structs are walked in place (up to 4 deep) and written back through their container. Visited objects are kept by
// reference identity. Bound: MaxObjects (a walk that hits it is truncated and refuses a slide).
//
// A hit is a Sims3.SimIFace.Vector3 (x, z) or the pos row of a Sims3.SimIFace.Matrix44 whose x, z lie in the window.
// Its key is the declaring type and field ("Ns.Type.field"); a hit inside a System collection carries the key of the
// field that holds the collection plus "[]". Each key has a kind from the classification table:
//   shift   a world position: moved by the step after the native passes (exact by the binade rule, else refused)
//   leave   not a world position (an offset, a UI point, a sentinel): left as it is
//   refuse  a position the walk cannot move correctly (a dictionary key, a cached inverse transform): refuses a slide
// A key not in the table is unclassified and refuses a one-way slide; once classified it no longer blocks. A position
// used as a dictionary or set key is always refuse (moving it breaks the hash). Household scope: a root the caller
// marks household (household, selected or unknown-scope Sim) and every static root count as household; a shift hit
// whose value lies in the dropped column refuses the slide whatever its owner (it would leave the window).
//
// Modes: 0 count only (the dry run: nothing written; with Record the shift hits are kept for Validate / Apply, the
// one-way path), 2 round trip (every non-leave, non-refuse hit moved by the step and back at once, compared bit for bit,
// restored on a mismatch, so the world is whole at every yield).
//
// Slices: with BudgetMs >= 0 and a Yield callback the walk yields whenever a slice has run BudgetMs (clock NowUs); the
// queue and the visited set are the resumable cursor. Past MaxTotalMs the walk stops as truncated (it must finish
// under the gate's fade). The heap can change between slices: a one-way slide uses the recorded shift hits only after
// Validate (every recorded holder still reads its recorded value) in the same tick as the slide, and the caller
// restarts the census when Validate or its root check fails.
using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;

namespace Atlas
{
    public sealed class RebaseWalk
    {
        public enum Kind { Unclassified, Shift, Leave, Refuse }
        public delegate bool Scope(object root);   // true: household, selected or unknown scope
        public delegate void Tick();               // a slice ended: lets the caller yield
        delegate void Setter(object value);
        delegate object Getter();
        sealed class Rec { public Getter Get; public Setter Set; public float X, Z; }

        public sealed class Row { public string Key; public Kind Kind; public int Hits, Dropped, Inexact, Household; public float X, Z; }

        // [verified] = meaning read in the decompile (Steam 1.67 scripts), file and line in docs/022 §8.8.12
        public static readonly string[] kTable = {
            "shift Sims3.Gameplay.Objects.Vehicles.CarNpcManager.mTargetMatrix",                  // V-038-5: pos row applied to a car [verified]
            "shift Sims3.Gameplay.Interactions.InteractionInstance.mSavedTargetPosition",        // target position, lot lookup [verified]
            "refuse Sims3.Gameplay.Core.Lot.mWorldToLotTransform",                               // inverse lot transform: refetch after L not built [verified field]
        };

        sealed class RefEq : IEqualityComparer<object>
        {
            public new bool Equals(object a, object b) { return ReferenceEquals(a, b); }
            public int GetHashCode(object o) { return RuntimeHelpers.GetHashCode(o); }
        }
        struct Work { public object O; public string Label; public bool Hh, Keyed; public int Depth; }

        // settings
        public float X0, X1, Z0, Z1;
        public int Dx, Dz, Mode, MaxObjects = 2000000, MaxDepth = int.MaxValue;
        public int BudgetMs = -1, MaxTotalMs = 20000;   // BudgetMs < 0: one slice; 0: yield after every object (self-check)
        public bool Record;                              // mode 0: keep the shift hits for Validate / Apply
        public Tick Yield;
        public delegate long Clock();                    // microseconds
        public Clock NowUs;                              // null: Environment.TickCount (10-16 ms steps); the game passes EA's StopWatch
        public readonly Dictionary<string, Kind> Table = new Dictionary<string, Kind>();
        // results
        public int Objects, Roots, StaticTypes, StaticFields, UnreadTypes, UnreadFields, Fields, InWindow, Moved, Skipped, Mismatches, Errors, DepthCut;
        int mDepth = -1;   // depth of the object being visited; roots and statics are pushed at depth 0
        public bool Truncated;
        public readonly Dictionary<string, Row> Rows = new Dictionary<string, Row>();
        public int Ms, Slices = 1, MaxSliceMs;
        public int Recorded { get { return mRec.Count; } }
        readonly List<Rec> mRec = new List<Rec>();
        long mSlice0, mTotal0;   // slice and walk start, microseconds
        long Now() { return NowUs != null ? NowUs() : Environment.TickCount * 1000L; }
        int SliceMs() { return (int)((Now() - mSlice0) / 1000); }
        int TotalMs() { return (int)((Now() - mTotal0) / 1000); }

        static readonly Dictionary<Type, FieldInfo[]> sFields = new Dictionary<Type, FieldInfo[]>();
        public static void Forget() { sFields.Clear(); }
        public static int CachedTypes { get { return sFields.Count; } }

        readonly Dictionary<object, bool> mSeen = new Dictionary<object, bool>(new RefEq());
        readonly Queue<Work> mQ = new Queue<Work>();

        public RebaseWalk()
        {
            foreach (string s in kTable)
            {
                int sp = s.IndexOf(' ');
                string k = s.Substring(0, sp), key = s.Substring(sp + 1);
                Table[key] = k == "shift" ? Kind.Shift : k == "leave" ? Kind.Leave : Kind.Refuse;
            }
        }

        public static bool IsPos(Type t) { return t != null && (t.FullName == "Sims3.SimIFace.Vector3" || t.FullName == "Sims3.SimIFace.Matrix44"); }
        static bool Inner(Type t) { string n = t.Namespace; return n != null && (n == "System" || n.StartsWith("System.")); }

        public void Run(IEnumerable<object> roots, Scope scope, IEnumerable<Type> staticTypes)
        {
            mTotal0 = mSlice0 = Now();
            foreach (object r in roots)
            {
                if (r == null) continue;
                Roots++;
                bool hh = true;
                try { hh = scope == null || scope(r); } catch (Exception) { hh = true; }
                Push(r, null, hh, false);
            }
            Drain();
            if (staticTypes != null) foreach (Type t in staticTypes) { if (!Slice()) break; Statics(t); Drain(); }
            int last = SliceMs(); if (last > MaxSliceMs) MaxSliceMs = last;
            Ms = TotalMs();
        }

        void Push(object o, string label, bool hh, bool keyed)
        {
            if (o == null || o is string || o is MemberInfo || o is Assembly || o is Module || o is RebaseWalk) return;
            if (o.GetType().IsValueType) return;   // boxed values are handled where they are found
            if (mSeen.ContainsKey(o)) return;
            if (mDepth + 1 > MaxDepth) { DepthCut++; return; }
            if (mSeen.Count >= MaxObjects) { Truncated = true; return; }
            mSeen[o] = true;
            Work w; w.O = o; w.Label = label; w.Hh = hh; w.Keyed = keyed; w.Depth = mDepth + 1;
            mQ.Enqueue(w);
        }

        // ends the slice when it has run its budget: yield, then false when the walk is past MaxTotalMs (truncated)
        bool Slice()
        {
            if (Truncated && TotalMs() > MaxTotalMs) return false;
            int ms = SliceMs();
            if (Yield == null || BudgetMs < 0 || ms < BudgetMs) return true;
            if (ms > MaxSliceMs) MaxSliceMs = ms;
            Slices++; Yield();
            mSlice0 = Now();
            if (TotalMs() <= MaxTotalMs) return true;
            Truncated = true;
            return false;
        }

        void Drain()
        {
            while (mQ.Count > 0)
            {
                Work w = mQ.Dequeue();
                Objects++;
                if (!Slice()) { mQ.Clear(); return; }
                mDepth = w.Depth;
                try { Visit(w); } catch (Exception) { Errors++; }
                mDepth = -1;
            }
        }

        static FieldInfo[] FieldsOf(Type t)
        {
            FieldInfo[] r;
            if (sFields.TryGetValue(t, out r)) return r;
            List<FieldInfo> l = new List<FieldInfo>();
            for (Type k = t; k != null && k != typeof(object); k = k.BaseType)
                foreach (FieldInfo f in k.GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
                {
                    Type ft = f.FieldType;
                    if (ft.IsPrimitive || ft.IsEnum || ft.IsPointer || ft == typeof(string) || ft == typeof(IntPtr) || ft == typeof(UIntPtr)) continue;
                    l.Add(f);
                }
            r = l.ToArray();
            sFields[t] = r;
            return r;
        }

        void Visit(Work w)
        {
            object o = w.O;
            Type t = o.GetType();
            Delegate d = o as Delegate;
            if (d != null)
            {
                Delegate[] all = d.GetInvocationList();
                foreach (Delegate x in all) if (x.Target != null) Push(x.Target, w.Label, w.Hh, false);
                return;
            }
            Array a = o as Array;
            if (a != null)
            {
                Type et = t.GetElementType();
                if (et.IsPrimitive || et.IsEnum || et == typeof(string)) return;
                string lab = w.Label ?? t.FullName + "[]";
                if (!lab.EndsWith("[]")) lab += "[]";
                if (a.Rank != 1) return;   // shortcut: multi-dimensional arrays are not walked (none seen holding positions); a census hit would add them
                int lo = a.GetLowerBound(0), n = a.Length;
                for (int i = 0; i < n; i++)
                {
                    object v = a.GetValue(lo + i);
                    if (v == null) continue;
                    int idx = lo + i;
                    Value(v, delegate(object nv) { a.SetValue(nv, idx); }, delegate { return a.GetValue(idx); }, lab, w.Hh, w.Keyed, 0);
                }
                return;
            }
            bool inner = Inner(t);
            foreach (FieldInfo f in FieldsOf(t))
            {
                Fields++;
                object v = f.GetValue(o);
                if (v == null) continue;
                string key = inner ? (w.Label ?? t.FullName) + "[]" : f.DeclaringType.FullName + "." + f.Name;
                bool keyed = w.Keyed || (inner && f.Name.ToLowerInvariant().Contains("key"));
                FieldInfo ff = f;
                Value(v, delegate(object nv) { ff.SetValue(o, nv); }, delegate { return ff.GetValue(o); }, key, w.Hh, keyed, 0);
            }
        }

        // one value found in a field, an element or a static: a position, a struct to walk, or a reference to queue
        // get reads the current box from its container (a struct inside a struct is written back through it)
        void Value(object v, Setter set, Getter get, string key, bool hh, bool keyed, int depth)
        {
            Type vt = v.GetType();
            if (IsPos(vt)) { Hit(v, set, get, key, hh, keyed); return; }
            if (!vt.IsValueType) { Push(v, key, hh, keyed); return; }
            if (vt.IsPrimitive || vt.IsEnum || depth >= 4) return;
            bool inner = Inner(vt);
            foreach (FieldInfo g in FieldsOf(vt))
            {
                object gv = g.GetValue(v);
                if (gv == null) continue;
                FieldInfo gg = g;
                string k = inner ? key : g.DeclaringType.FullName + "." + g.Name;
                bool kd = keyed || (inner && g.Name.ToLowerInvariant().Contains("key"));
                Value(gv, delegate(object nv) { object pb = get(); gg.SetValue(pb, nv); set(pb); }, delegate { return gg.GetValue(get()); }, k, hh, kd, depth + 1);
            }
        }

        static FieldInfo F(Type t, string n) { return t.GetField(n, BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic); }

        bool In(float x, float z) { return x >= X0 && x < X1 && z >= Z0 && z < Z1; }
        static bool Exact(float v, float d) { if (d == 0f) return true; float a = (float)(v + d); float b = (float)(a - d); return b == v && (double)a == (double)v + (double)d; }

        // box: a boxed Vector3 or Matrix44; for a Matrix44 the pos row (a Vector4 box) carries x, z
        void Hit(object box, Setter set, Getter get, string key, bool hh, bool keyed)
        {
            Type bt = box.GetType();
            bool mat = bt.FullName == "Sims3.SimIFace.Matrix44";
            FieldInfo posF = mat ? F(bt, "pos") : null;
            object p = mat ? posF.GetValue(box) : box;
            if (p == null) return;
            FieldInfo fx = F(p.GetType(), "x"), fz = F(p.GetType(), "z");
            if (fx == null || fz == null) { Errors++; return; }
            float x = (float)fx.GetValue(p), z = (float)fz.GetValue(p);
            if (!In(x, z)) return;
            InWindow++;
            Row row;
            if (!Rows.TryGetValue(key, out row))
            {
                row = new Row(); row.Key = key; row.X = x; row.Z = z;
                Kind k;
                row.Kind = keyed ? Kind.Refuse : Table.TryGetValue(key, out k) ? k : Kind.Unclassified;
                Rows[key] = row;
            }
            row.Hits++;
            if (hh) row.Household++;
            bool exact = Exact(x, Dx) && Exact(z, Dz);
            if (!exact) row.Inexact++;
            if (!In((float)(x + Dx), (float)(z + Dz))) row.Dropped++;
            if (Mode == 0) { if (Record && row.Kind == Kind.Shift && exact) { Rec r = new Rec(); r.Get = get; r.Set = set; r.X = x; r.Z = z; mRec.Add(r); } return; }
            if (row.Kind == Kind.Leave || row.Kind == Kind.Refuse) return;
            if (!exact) { Skipped++; return; }
            Write(box, posF, p, fx, fz, set, (float)(x + Dx), (float)(z + Dz));
            // round trip: back by the step, then the bits must be the ones read
            Write(box, posF, p, fx, fz, set, (float)((float)(x + Dx) - Dx), (float)((float)(z + Dz) - Dz));
            if ((float)fx.GetValue(p) == x && (float)fz.GetValue(p) == z && Bits((float)fx.GetValue(p)) == Bits(x) && Bits((float)fz.GetValue(p)) == Bits(z)) Moved++;
            else { Mismatches++; Write(box, posF, p, fx, fz, set, x, z); }
        }
        static int Bits(float f) { return BitConverter.ToInt32(BitConverter.GetBytes(f), 0); }

        // the position row of a recorded hit as it is now; false = gone or not a position
        static bool Read(Rec r, out object box, out FieldInfo posF, out object p, out FieldInfo fx, out FieldInfo fz)
        {
            box = r.Get(); posF = null; p = null; fx = fz = null;
            if (box == null || !IsPos(box.GetType())) return false;
            if (box.GetType().FullName == "Sims3.SimIFace.Matrix44") { posF = F(box.GetType(), "pos"); p = posF.GetValue(box); } else p = box;
            fx = F(p.GetType(), "x"); fz = F(p.GetType(), "z");
            return fx != null && fz != null;
        }

        // every recorded shift holder still holds the value the census read, bit for bit; run in the slide's own tick
        public bool Validate()
        {
            foreach (Rec r in mRec)
            {
                object box, p; FieldInfo posF, fx, fz;
                try { if (!Read(r, out box, out posF, out p, out fx, out fz)) return false; if (Bits((float)fx.GetValue(p)) != Bits(r.X) || Bits((float)fz.GetValue(p)) != Bits(r.Z)) return false; }
                catch (Exception) { return false; }
            }
            return true;
        }

        // one-way: the recorded shift holders move by the step (after the native PASS, before the task yields)
        public int Apply()
        {
            int n = 0;
            foreach (Rec r in mRec)
            {
                object box, p; FieldInfo posF, fx, fz;
                try { if (!Read(r, out box, out posF, out p, out fx, out fz)) { Errors++; continue; } Write(box, posF, p, fx, fz, r.Set, (float)(r.X + Dx), (float)(r.Z + Dz)); n++; }
                catch (Exception) { Errors++; }
            }
            Moved += n;
            return n;
        }

        static void Write(object box, FieldInfo posF, object p, FieldInfo fx, FieldInfo fz, Setter set, float x, float z)
        {
            fx.SetValue(p, x); fz.SetValue(p, z);
            if (posF != null) posF.SetValue(box, p);
            set(box);
        }

        void Statics(Type t)
        {
            if (t == null || t.ContainsGenericParameters) return;
            FieldInfo[] fs;
            try { fs = t.GetFields(BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly); }
            catch (Exception) { Errors++; return; }
            bool any = false, init = t.TypeInitializer != null, unread = false;
            foreach (FieldInfo f in fs)
            {
                if (f.IsLiteral) continue;
                Type ft = f.FieldType;
                if (ft.IsPrimitive || ft.IsEnum || ft == typeof(string) || ft.IsPointer) continue;
                any = true;
                string key = t.FullName + "." + f.Name;
                if (init)
                {
                    // reading would run the type initializer: never read; a classified leave key does not count
                    Kind k;
                    if (Table.TryGetValue(key, out k) && k == Kind.Leave) continue;
                    UnreadFields++; unread = true;
                    continue;
                }
                StaticFields++;
                object v;
                try { v = f.GetValue(null); } catch (Exception) { Errors++; continue; }
                if (v == null) continue;
                FieldInfo ff = f;
                Value(v, delegate(object nv) { ff.SetValue(null, nv); }, delegate { return ff.GetValue(null); }, key, true, false, 0);
            }
            if (any) StaticTypes++;
            if (unread) UnreadTypes++;
        }

        // ---- verdict ----

        public int Count(Kind k) { int n = 0; foreach (Row r in Rows.Values) if (r.Kind == k) n += r.Hits; return n; }
        public int Keys(Kind k) { int n = 0; foreach (Row r in Rows.Values) if (r.Kind == k) n++; return n; }

        // null: a one-way slide may run; else why not
        public string Block()
        {
            if (Truncated) return "walk-truncated at " + MaxObjects + " objects";
            int un = Count(Kind.Unclassified), rf = Count(Kind.Refuse);
            if (un > 0) return "unclassified script positions: " + un + " hits in " + Keys(Kind.Unclassified) + " fields";
            if (rf > 0) return "refuse-class script positions: " + rf + " hits in " + Keys(Kind.Refuse) + " fields";
            if (UnreadFields > 0) return "statics behind type initializers not read: " + UnreadFields + " fields in " + UnreadTypes + " types";
            int dropped = 0, inexact = 0, hh = 0;
            foreach (Row r in Rows.Values) if (r.Kind == Kind.Shift) { dropped += r.Dropped; inexact += r.Inexact; if (r.Dropped > 0) hh += r.Household; }
            if (dropped > 0) return "shift positions in the dropped column: " + dropped + " (household scope " + hh + ")";
            if (inexact > 0) return "shift positions not exact by the step: " + inexact;
            return null;
        }

        public string Line()
        {
            return "objects " + Objects + " (roots " + Roots + ", statics read " + StaticFields + " in " + StaticTypes + " types, unread " + UnreadFields + " in " + UnreadTypes
                + " types), fields " + Fields + ", in the window " + InWindow + " (shift " + Count(Kind.Shift) + ", leave " + Count(Kind.Leave) + ", refuse " + Count(Kind.Refuse)
                + ", unclassified " + Count(Kind.Unclassified) + " in " + Keys(Kind.Unclassified) + " fields), moved " + Moved + ", skipped " + Skipped + ", mismatches " + Mismatches
                + ", errors " + Errors + (DepthCut > 0 ? ", depth cut " + DepthCut : "") + (Truncated ? ", TRUNCATED" : "") + ", " + Ms + " ms in " + Slices + " slices (max " + MaxSliceMs + " ms)"
                + (Record ? ", recorded shift holders " + mRec.Count : "");
        }

        // the census rows, most hits first
        public List<Row> Sorted()
        {
            List<Row> l = new List<Row>(Rows.Values);
            l.Sort(delegate(Row a, Row b) { int c = b.Hits.CompareTo(a.Hits); return c != 0 ? c : string.CompareOrdinal(a.Key, b.Key); });
            return l;
        }
    }
}
