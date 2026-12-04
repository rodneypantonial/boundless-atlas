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
//   derived recomputed from the native side after the slide by the caller (a cached inverse transform): left here
//   refuse  a position the walk cannot move correctly (a dictionary key): refuses a slide
// A shift row may carry "unless <field>": a hit whose holder has that sibling field set (not its default value) is a
// relative value (an effect parented to a slot) and is left, under its own row "<key> (<field> set)".
// "shift <key> if <field>" is the inverse: shifted only while the holder's tag field is set; a hit whose tag is its
// default (GameObjectHitType.None, ScenePickObjectType.None: no hit, no pick) is an unset value and goes to the leave
// row "<key> (<field> unset)". "shift <key> zero-unset": a hit whose x, y and z are all +0 bit for bit is EA's
// never-written default (Vector3.Empty) and goes to the leave row "<key> (zero, unset)": not a world position, so it is
// never counted in the dropped column and never moved. Without a row option (0, 0, 0) is a world position as any other.
// Fixed holders (the caller's world lot: corners, position and entry point from the terrain extents) are left under
// "<key> (world frame)". Family rule: a key not in the table whose field name ends in a direction, colour or rotation
// word (Fwd, Forward, Direction, Dir, Normal, Color, Rotation, or the name Up) is leave; the row carries Family.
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
        public enum Kind { Unclassified, Shift, Leave, Refuse, Derived }
        public delegate bool Scope(object root);   // true: household, selected or unknown scope
        public delegate void Tick();               // a slice ended: lets the caller yield
        // where a value lives: a field of H (H null: a static), element I of array H (F null), or field F of the struct at P
        // (a struct inside a struct, written back through it). Built only for hits: no allocation per walked field.
        sealed class LocBox { public Loc L; }
        struct Loc { public object H; public FieldInfo F; public int I; public LocBox P; }
        sealed class Rec { public Loc L; public float X, Z; }
        // per type: the walked fields, their keys and whether a collection field name says "key"
        sealed class TypeInfo { public FieldInfo[] F; public string[] Key; public bool[] KeyName; public bool Inner; }

        public sealed class Row { public string Key; public Kind Kind; public int Hits, Dropped, Inexact, Household; public float X, Z; public string Family; }

        // Every key the live census showed (SV 12-04, two jobs, docs/022 §8.8.28) plus same-pattern siblings read in the
        // decompile (Steam 1.67 scripts). [verified] = meaning read in the decompile: writers and readers of the field.
        public static readonly string[] kTable = {
            "shift Sims3.Gameplay.Objects.Vehicles.CarNpcManager.mTargetMatrix",                  // V-038-5: pos row applied to a car [verified]
            "shift Sims3.Gameplay.Interactions.InteractionInstance.mSavedTargetPosition",        // target position, lot lookup [verified]
            "derived Sims3.Gameplay.Core.Lot.mWorldToLotTransform",                              // World.LotGetWorldToLotTransform(lot id), refetched [verified]
            "shift Sims3.Gameplay.Core.Lot.mPosition",                                           // corner average, Position [verified]
            "shift Sims3.Gameplay.Core.Lot.mLotEntryPnts[]",                                     // edge midpoints toward the road [verified]
            "shift Sims3.Gameplay.Core.Lot.mBestRouteIntoLotLocation",                           // route target into the lot [verified]
            "shift Sims3.Gameplay.Core.Corners.mPoints[]",                                       // built from LotCorners / Rect / world points only [verified]
            "shift Sims3.Gameplay.Core.DynamicRegionBase.mFootprintPosition",                    // region centroid, footprint SetPosition [verified]
            "shift Sims3.Gameplay.Objects.Vehicles.StreetParking+ParkingSpot.Position",          // spot position, car matrix pos row [verified]
            "shift Sims3.Gameplay.Objects.Vehicles.CarOwnable.mGetInChirpSoundPosition",         // car position, Audio.StartSound [verified]
            "shift Sims3.Gameplay.Objects.Counters.Cabinetry.mBuildBuyPosition",                 // compared with Position after build-buy [verified]
            "shift Sims3.Gameplay.Objects.Seating.ChairSectional.mBuildBuyPosition",             // same pattern as Cabinetry [verified]
            "shift Sims3.Gameplay.Objects.HobbiesSkills.BandInstrument.mInstrumentPos",          // Position or actor position + offset, SetPosition [verified]
            "shift Sims3.Gameplay.ActorSystems.PetManager.FavoriteSleepingSpotPosition",         // compared with object Position [verified]
            "shift Sims3.Gameplay.Pools.SkatableTerrain.mOuterRouteVerts[][]",                   // skate lane points from Position [verified]
            "shift Sims3.Gameplay.Pools.SkatableTerrain.mInnerRouteVerts[][]",                   // [verified]
            "shift Sims3.Gameplay.Pools.SkatableTerrain.mCornerVectors[]",                       // rink bounds from Position [verified]
            "shift Sims3.Gameplay.Pools.SkatableTerrain.mShorelinePoints[]",                     // world shoreline points [inferred: name, same class]
            "shift Sims3.Gameplay.Objects.SkatingRink.mOuterRouteVerts[][]",                     // CreateRinkBounds(Position) / lanes [verified]
            "shift Sims3.Gameplay.Objects.SkatingRink.mInnerRouteVerts[][]",                     // [verified]
            "shift Sims3.Gameplay.Objects.SkatingRink.mCornerVectors[]",                         // [verified]
            "shift ScriptCore.VisualEffect.mPos unless mParentId",                               // world position, or slot offset when parented [verified]
            "leave ScriptCore.VisualEffect.mTargetPos",                                          // offset from the target slot or bone [verified]
            "leave ScriptCore.VisualEffect.mFwd",                                                // direction [verified]
            "leave ScriptCore.VisualEffect.mUp",                                                 // direction [verified]
            "leave Sims3.SimIFace.Quaternion.v",                                                 // rotation vector part [verified]
            "leave Sims3.Gameplay.Objects.Counters.Cabinetry.mBuildBuyForward",                  // ForwardVector [verified]
            "leave Sims3.Gameplay.Objects.Counters.Cabinetry.mNewForward",                       // SetForward argument [verified]
            "leave Sims3.Gameplay.Objects.Environment.SwingSet.mBuildBuyForward",                // ForwardVector [verified]
            "leave Sims3.Gameplay.Objects.HobbiesSkills.BandInstrument.mInstrumentFwd",          // ForwardVector [verified]
            "leave Sims3.Gameplay.CAS.CASFairyData.mWingColor",                                  // an RGB colour [verified]
            "leave Sims3.Gameplay.ThoughtBalloons.ThoughtBalloonManager+BalloonData.mOffset",    // added to a slot position [verified]
            // AtlasPondSet 12-04 (docs/022 §8.8.41): 7 more live keys plus same-code siblings
            "derived Sims3.Gameplay.Core.DynamicSimFootprint.mDynamicFootprintVertices[]",         // scratch: rewritten from PositionOnFloor right before its only reader, Route.AddDiscourageFootprint (native copy moves natively) [verified]
            "derived Sims3.Gameplay.Core.DynamicSimFootprint.mDynamicTurnHelperFootprintVertices[]", // same, for Route.AddPrivateFootprint (large animals, boats) [verified]
            "shift Sims3.Gameplay.Objects.Environment.Sprinkler.mDiscourageFootprintPoints[]",      // built once, read later by SetPuddles: a world polygon [verified]
            "shift Sims3.UI.ScenePickArgs.mWorldPos if mObjectType",                              // last mouse pick, read by PickObjectTask / hover; None = no pick [verified]
            "shift Sims3.UI.ScenePickArgs.mDisplayPos if mObjectType",                            // camera lerp target of the pick [verified]
            "shift Sims3.SimIFace.GameObjectHit.mPoint if mType",                                 // held by queued interactions (GoHere targets); None = no hit [verified]
            "shift Sims3.Gameplay.Careers.CareerSelectionModel.mPrevPosition zero-unset",         // camera target to restore (CameraController.GetTarget) [verified]; zero = never written [inferred]
            "shift Sims3.UI.MapTagPickerDialog.mPrevPosition zero-unset",                         // same pattern [verified writer]
            "shift Sims3.UI.Hud.OpportunityDialog.mPrevPosition zero-unset",                      // same pattern [verified writer]
            "leave Sims3.Gameplay.Objects.SnowWaterFight+PlayWith+Definition.mHitPosition",       // scratch: set from the pick at the top of Test, read in the same Test [verified]
        };
        readonly Dictionary<string, string> mUnless = new Dictionary<string, string>(), mIf = new Dictionary<string, string>();
        readonly Dictionary<string, bool> mZero = new Dictionary<string, bool>();
        // holders whose positions stay in the terrain frame (the world lot's): value null = every field, else that field only
        public readonly Dictionary<object, string> Fixed = new Dictionary<object, string>(new RefEq());

        sealed class RefEq : IEqualityComparer<object>
        {
            public new bool Equals(object a, object b) { return ReferenceEquals(a, b); }
            public int GetHashCode(object o) { return RuntimeHelpers.GetHashCode(o); }
        }
        struct Work { public object O; public string Label; public bool Hh, Keyed; public int Depth; public Type R; }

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
        // Registry (docs/022 §8.8.29, [Rebase] RdRegistry): the root (or static) type every queued object was first
        // reached from, the types and the deepest object depth where a non-leave hit was found, and every root type seen.
        // A walk of only those root types (plus types not seen) and statics, to that depth, sees the same hits on the same
        // heap: every object on the census path from its root lies at depth <= the hit's depth (BFS), so it is reached.
        Type mRoot;
        public readonly Dictionary<Type, bool> HitRoots = new Dictionary<Type, bool>(), RootTypes = new Dictionary<Type, bool>();
        public int HitDepth;
        public bool Truncated;
        public readonly Dictionary<string, Row> Rows = new Dictionary<string, Row>();
        public int Ms, Slices = 1, MaxSliceMs;
        public int Recorded { get { return mRec.Count; } }
        readonly List<Rec> mRec = new List<Rec>();
        long mSlice0, mTotal0;   // slice and walk start, microseconds
        long Now() { return NowUs != null ? NowUs() : Environment.TickCount * 1000L; }
        int SliceMs() { return (int)((Now() - mSlice0) / 1000); }
        int TotalMs() { return (int)((Now() - mTotal0) / 1000); }

        static readonly Dictionary<Type, TypeInfo> sFields = new Dictionary<Type, TypeInfo>();
        public static void Forget() { sFields.Clear(); }
        public static int CachedTypes { get { return sFields.Count; } }

        readonly Dictionary<object, bool> mSeen = new Dictionary<object, bool>(new RefEq());
        readonly Queue<Work> mQ = new Queue<Work>();
        int mTick;   // objects since the last clock read

        public RebaseWalk()
        {
            foreach (string s in kTable) AddRow(s);
        }

        // one table row: "<kind> <key>", "shift <key> unless <field>", "shift <key> if <field>" or "shift <key> zero-unset"
        public void AddRow(string s)
        {
            int sp = s.IndexOf(' ');
            string k = s.Substring(0, sp), key = s.Substring(sp + 1);
            int u = key.IndexOf(" unless "), f = key.IndexOf(" if ");
            if (u > 0) { string g = key.Substring(u + 8); key = key.Substring(0, u); mUnless[key] = g; Table[key + " (" + g + " set)"] = Kind.Leave; }
            else if (f > 0) { string g = key.Substring(f + 4); key = key.Substring(0, f); mIf[key] = g; Table[key + " (" + g + " unset)"] = Kind.Leave; }
            else if (key.EndsWith(" zero-unset")) { key = key.Substring(0, key.Length - 11); mZero[key] = true; Table[key + " (zero, unset)"] = Kind.Leave; }
            Table[key] = k == "shift" ? Kind.Shift : k == "leave" ? Kind.Leave : k == "derived" ? Kind.Derived : Kind.Refuse;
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
                mRoot = r.GetType(); RootTypes[mRoot] = true;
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
            Work w; w.O = o; w.Label = label; w.Hh = hh; w.Keyed = keyed; w.Depth = mDepth + 1; w.R = mRoot;
            mQ.Enqueue(w);
        }

        // ends the slice when it has run its budget: yield, then false when the walk is past MaxTotalMs (truncated)
        bool Slice()
        {
            if (Yield == null || BudgetMs < 0) return true;
            if (BudgetMs > 0 && (++mTick & 63) != 0) return true;   // the game's clock is an internal call: read it every 64 objects
            if (Truncated && TotalMs() > MaxTotalMs) return false;
            int ms = SliceMs();
            if (ms < BudgetMs) return true;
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
                mDepth = w.Depth; mRoot = w.R;
                try { Visit(w); } catch (Exception) { Errors++; }
                mDepth = -1;
            }
        }

        static TypeInfo FieldsOf(Type t)
        {
            TypeInfo r;
            if (sFields.TryGetValue(t, out r)) return r;
            List<FieldInfo> l = new List<FieldInfo>();
            for (Type k = t; k != null && k != typeof(object); k = k.BaseType)
                foreach (FieldInfo f in k.GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
                {
                    Type ft = f.FieldType;
                    if (ft.IsPrimitive || ft.IsEnum || ft.IsPointer || ft == typeof(string) || ft == typeof(IntPtr) || ft == typeof(UIntPtr)) continue;
                    l.Add(f);
                }
            r = new TypeInfo(); r.F = l.ToArray(); r.Inner = Inner(t);
            r.Key = new string[r.F.Length]; r.KeyName = new bool[r.F.Length];
            for (int i = 0; i < r.F.Length; i++) { r.Key[i] = r.F[i].DeclaringType.FullName + "." + r.F[i].Name; r.KeyName[i] = r.F[i].Name.ToLowerInvariant().Contains("key"); }
            sFields[t] = r;
            return r;
        }

        static Loc At(object h, FieldInfo f, int i, LocBox p) { Loc l; l.H = h; l.F = f; l.I = i; l.P = p; return l; }
        static object Get(Loc l)
        {
            if (l.P != null) return l.F.GetValue(Get(l.P.L));
            return l.F == null ? ((Array)l.H).GetValue(l.I) : l.F.GetValue(l.H);
        }
        static void Set(Loc l, object v)
        {
            if (l.P != null) { object pb = Get(l.P.L); l.F.SetValue(pb, v); Set(l.P.L, pb); return; }
            if (l.F == null) ((Array)l.H).SetValue(v, l.I); else l.F.SetValue(l.H, v);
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
                    Value(v, At(a, null, lo + i, null), lab, w.Hh, w.Keyed, 0);
                }
                return;
            }
            TypeInfo ti = FieldsOf(t);
            string innerKey = ti.Inner ? (w.Label ?? t.FullName) + "[]" : null;
            for (int i = 0; i < ti.F.Length; i++)
            {
                Fields++;
                object v = ti.F[i].GetValue(o);
                if (v == null) continue;
                Value(v, At(o, ti.F[i], 0, null), ti.Inner ? innerKey : ti.Key[i], w.Hh, w.Keyed || (ti.Inner && ti.KeyName[i]), 0);
            }
        }

        // one value found in a field, an element or a static: a position, a struct to walk, or a reference to queue
        // l is where it lives (a struct inside a struct is written back through it)
        void Value(object v, Loc l, string key, bool hh, bool keyed, int depth)
        {
            Type vt = v.GetType();
            if (IsPos(vt)) { Hit(v, l, key, hh, keyed); return; }
            if (!vt.IsValueType) { Push(v, key, hh, keyed); return; }
            if (vt.IsPrimitive || vt.IsEnum || depth >= 4) return;
            TypeInfo ti = FieldsOf(vt);
            if (ti.F.Length == 0) return;
            LocBox pb = new LocBox(); pb.L = l;
            for (int i = 0; i < ti.F.Length; i++)
            {
                object gv = ti.F[i].GetValue(v);
                if (gv == null) continue;
                Value(gv, At(null, ti.F[i], 0, pb), ti.Inner ? key : ti.Key[i], hh, keyed || (ti.Inner && ti.KeyName[i]), depth + 1);
            }
        }

        // "unless <field>" / "if <field>": is the holder's sibling field set (not its type's default value); a holder that is
        // a struct is read through its container
        string Unless(string key, Loc l)
        {
            string g; bool inv = false;
            if (!mUnless.TryGetValue(key, out g)) { if (!mIf.TryGetValue(key, out g)) return key; inv = true; }
            if (l.F == null) return key;
            object h = l.P != null ? Get(l.P.L) : l.H;
            if (h == null) return key;
            FieldInfo f = F(h.GetType(), g);
            if (f == null) return key;   // no such sibling: the row's own kind
            object v = f.GetValue(h);
            object zero = f.FieldType.IsValueType ? Activator.CreateInstance(f.FieldType) : null;
            bool set = !(v == null ? zero == null : v.Equals(zero));
            if (inv) return set ? key : key + " (" + g + " unset)";
            return set ? key + " (" + g + " set)" : key;
        }
        bool IsFixed(Loc l)
        {
            while (l.P != null) l = l.P.L;
            string f;
            return l.H != null && Fixed.TryGetValue(l.H, out f) && (f == null || (l.F != null && l.F.Name == f));
        }
        // family rule: a field named for a direction, colour or rotation is not a world position [inferred: names; the 61
        // such Vector3 fields of the 1.67 scripts are all directions, colours or rotations, 9 of them read and verified]
        public static string Family(string key)
        {
            string n = key; while (n.EndsWith("[]")) n = n.Substring(0, n.Length - 2);
            n = n.Substring(n.LastIndexOf('.') + 1);
            if (n.StartsWith("m_") || n.StartsWith("s_")) n = n.Substring(2); else if (n.Length > 1 && (n[0] == 'm' || n[0] == 's') && char.IsUpper(n[1])) n = n.Substring(1);
            if (n == "Up") return "direction";
            foreach (string w in new string[] { "Fwd", "Forward", "Direction", "Dir", "Normal" }) if (n.EndsWith(w)) return "direction";
            foreach (string w in new string[] { "Color", "Colour", "Colors", "Colours" }) if (n.EndsWith(w)) return "colour";
            return n.EndsWith("Rotation") ? "rotation" : null;
        }

        static FieldInfo F(Type t, string n) { return t.GetField(n, BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic); }

        bool In(float x, float z) { return x >= X0 && x < X1 && z >= Z0 && z < Z1; }
        static bool Exact(float v, float d) { if (d == 0f) return true; float a = (float)(v + d); float b = (float)(a - d); return b == v && (double)a == (double)v + (double)d; }

        // box: a boxed Vector3 or Matrix44; for a Matrix44 the pos row (a Vector4 box) carries x, z
        void Hit(object box, Loc l, string key, bool hh, bool keyed)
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
            key = Unless(key, l);
            bool fixedHit = Fixed.Count > 0 && IsFixed(l);
            if (fixedHit) key += " (world frame)";
            else if (Bits(x) == 0 && Bits(z) == 0 && mZero.ContainsKey(key)) { FieldInfo fy = F(p.GetType(), "y"); if (fy != null && Bits((float)fy.GetValue(p)) == 0) key += " (zero, unset)"; }
            Row row;
            if (!Rows.TryGetValue(key, out row))
            {
                row = new Row(); row.Key = key; row.X = x; row.Z = z;
                Kind k;
                if (keyed) row.Kind = Kind.Refuse;
                else if (fixedHit) row.Kind = Kind.Leave;
                else if (Table.TryGetValue(key, out k)) row.Kind = k;
                else if ((row.Family = Family(key)) != null) row.Kind = Kind.Leave;
                else row.Kind = Kind.Unclassified;
                Rows[key] = row;
            }
            row.Hits++;
            if (hh) row.Household++;
            if (row.Kind != Kind.Leave && mRoot != null) { HitRoots[mRoot] = true; if (mDepth > HitDepth) HitDepth = mDepth; }
            bool exact = Exact(x, Dx) && Exact(z, Dz);
            if (!exact) row.Inexact++;
            if (!In((float)(x + Dx), (float)(z + Dz))) row.Dropped++;
            if (Mode == 0) { if (Record && row.Kind == Kind.Shift && exact) { Rec r = new Rec(); r.L = l; r.X = x; r.Z = z; mRec.Add(r); } return; }
            if (row.Kind == Kind.Leave || row.Kind == Kind.Refuse || row.Kind == Kind.Derived) return;
            if (!exact) { Skipped++; return; }
            Write(box, posF, p, fx, fz, l, (float)(x + Dx), (float)(z + Dz));
            // round trip: back by the step, then the bits must be the ones read
            Write(box, posF, p, fx, fz, l, (float)((float)(x + Dx) - Dx), (float)((float)(z + Dz) - Dz));
            if ((float)fx.GetValue(p) == x && (float)fz.GetValue(p) == z && Bits((float)fx.GetValue(p)) == Bits(x) && Bits((float)fz.GetValue(p)) == Bits(z)) Moved++;
            else { Mismatches++; Write(box, posF, p, fx, fz, l, x, z); }
        }
        static int Bits(float f) { return BitConverter.ToInt32(BitConverter.GetBytes(f), 0); }

        // the position row of a recorded hit as it is now; false = gone or not a position
        static bool Read(Rec r, out object box, out FieldInfo posF, out object p, out FieldInfo fx, out FieldInfo fz)
        {
            box = Get(r.L); posF = null; p = null; fx = fz = null;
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
                try { if (!Read(r, out box, out posF, out p, out fx, out fz)) { Errors++; continue; } Write(box, posF, p, fx, fz, r.L, (float)(r.X + Dx), (float)(r.Z + Dz)); n++; }
                catch (Exception) { Errors++; }
            }
            Moved += n;
            return n;
        }

        static void Write(object box, FieldInfo posF, object p, FieldInfo fx, FieldInfo fz, Loc l, float x, float z)
        {
            fx.SetValue(p, x); fz.SetValue(p, z);
            if (posF != null) posF.SetValue(box, p);
            Set(l, box);
        }

        void Statics(Type t)
        {
            if (t == null || t.ContainsGenericParameters) return;
            FieldInfo[] fs;
            try { fs = t.GetFields(BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly); }
            catch (Exception) { Errors++; return; }
            bool any = false, init = t.TypeInitializer != null, unread = false;
            mRoot = t;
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
                Value(v, At(null, f, 0, null), key, true, false, 0);
            }
            if (any) StaticTypes++;
            if (unread) UnreadTypes++;
        }

        // ---- registry (§8.8.29) ----

        // the roots a registry walk visits: types with a hit in the census, and types the census never saw as a root
        // shortcut: a holder created later under a root type the census saw without a hit is missed until the next
        // census (the background census reruns; RdRegistry=2 compares with the full walk). Upgrade: per-type create hooks.
        public static List<object> RegistryRoots(IEnumerable<object> all, RebaseWalk census)
        {
            List<object> l = new List<object>();
            foreach (object o in all) { if (o == null) continue; Type t = o.GetType(); if (census.HitRoots.ContainsKey(t) || !census.RootTypes.ContainsKey(t)) l.Add(o); }
            return l;
        }
        public static List<Type> RegistryStatics(IEnumerable<Type> all, RebaseWalk census)
        {
            List<Type> l = new List<Type>();
            if (all != null) foreach (Type t in all) if (census.HitRoots.ContainsKey(t)) l.Add(t);
            return l;
        }
        // the same verdict: every row with the same kind and the same hit, dropped, inexact and household counts; null = equal
        public static string Diff(RebaseWalk a, RebaseWalk b)
        {
            foreach (Row r in a.Rows.Values)
            {
                Row o; if (!b.Rows.TryGetValue(r.Key, out o)) return "row " + r.Key + " only in the first walk";
                if (o.Kind != r.Kind || o.Hits != r.Hits || o.Dropped != r.Dropped || o.Inexact != r.Inexact || o.Household != r.Household)
                    return "row " + r.Key + ": hits " + r.Hits + " vs " + o.Hits + ", dropped " + r.Dropped + " vs " + o.Dropped + ", household " + r.Household + " vs " + o.Household;
            }
            foreach (string k in b.Rows.Keys) if (!a.Rows.ContainsKey(k)) return "row " + k + " only in the second walk";
            if (a.mRec.Count != b.mRec.Count) return "recorded " + a.mRec.Count + " vs " + b.mRec.Count;
            if (a.UnreadFields != b.UnreadFields) return "unread statics " + a.UnreadFields + " vs " + b.UnreadFields;
            return null;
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
                + " types), fields " + Fields + ", in the window " + InWindow + " (shift " + Count(Kind.Shift) + ", leave " + Count(Kind.Leave) + ", derived " + Count(Kind.Derived) + ", refuse " + Count(Kind.Refuse)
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
