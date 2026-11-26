// Our own reader of EA's script stream (resource 0x06B981ED, the PersistWriter format; docs/035). Resumable: a cursor
// that does at most K units per Step under a time budget, so a page-in never runs one whole stream read in one tick
// (docs/023 §9.9). Pure: no EA types here. What EA decides per class (type, constructor, field match, formatter) comes
// from the binder (ReaderGame.cs in game, the offline test binder in tools/stream-reader-test).
//
// Stages (one unit = one class or one record):
//   header    version 1280..1535, tag, counts, offset table, resource key table
//   classes   class table: encoded type and field list per class; the binder resolves each
//   validate  every record parsed without building anything: ours, fix-up, or unknown (= fall back to EA's reader
//             for the whole stream, before any constructor ran)
//   precreate records n-1..0 (EA's first pass): objects, arrays, strings, boxed values; fix-up records are skipped
//   create    records n-1..0 (EA's second pass): fields, elements, collections. A reference to a fix-up record leaves a
//             patch (field or array slot); a collection that would copy unresolved content is deferred whole
//   ready     tables in EA's layout; Finish (inside EA's load call, sim thread) lets the binder's engine precreate the
//             fix-up records, then walks n-1..0 once: EA creates fix-up and deferred records, patches are applied.
// Kept equal to EA's two passes: same order, the same retries of a failed constructor, the same per-field and
// per-record exception swallowing. Where a deferral could change what a record copies, validation falls back instead.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using System.Text;

namespace Atlas
{
    public delegate long SrClock(); // microseconds

    // An encoded type of the class table: Tag 0 = name, 1 pointer, 2 by-ref, 3 vector, 4 the one compiler-made nested
    // class of Name, 0x10 + r multi-dimensional rank r + 1, 0x20 + k generic with k + 1 arguments (Inner = definition).
    public sealed class SrType
    {
        public int Tag; public string Name; public SrType Inner; public SrType[] Args;
        public override string ToString()
        {
            switch (Tag)
            {
                case 0: return Name;
                case 1: return Inner + "*";
                case 2: return Inner + "&";
                case 3: return Inner + "[]";
                case 4: return Name + "+<>";
            }
            if ((Tag & 0xF0) == 0x10) return Inner + "[" + new string(',', Tag & 0xF) + "]";
            StringBuilder s = new StringBuilder(Inner.ToString()).Append('<');
            for (int i = 0; i < Args.Length; i++) { if (i > 0) s.Append(','); s.Append(Args[i]); }
            return s.Append('>').ToString();
        }
    }

    public sealed class SrClass
    {
        public const byte KNull = 0, KPlain = 1, KValue = 2, KString = 3, KList = 4, KQueue = 5, KStack = 6, KArrayList = 7, KDict = 8, KFix = 9;
        public static readonly string[] KindNames = { "null", "plain", "value", "string", "list", "queue", "stack", "arraylist", "dictionary", "fix-up" };
        // from the stream
        public SrType Enc; public string Name; public int Start;
        public string[] FieldNames; public byte[] FieldCodes; // FieldNames null: count -1 in the stream
        // from the binder
        public Type Type; public byte Kind; public string FixWhy; // FixWhy: why the class is a fix-up (log)
        public bool Persistable; public ConstructorInfo Ctor;
        public FieldInfo[] Fi; public Type[] Unnull;           // per stream field; Fi null = EA reads and drops it
        public Type ElemArray;                                  // list kinds: T[]
        public MethodInfo Adder;                                // queue, stack: Enqueue / Push
        public byte KeyCode, ValCode;                           // dictionary kinds: EA's code for K and V (16, 17 -> 1)
    }

    // Static IL census of the constructors our reader may run ticks before EA's call (docs/035 §4.1, §9, §10): a class is
    // built early only when its parameterless constructor, the base constructors it calls, the methods of its own class
    // chain they call and the type initializers on the chain store no static field, take no static field address, make no
    // delegate, no indirect or virtual call, and call nothing outside the class chain except object's constructor and
    // mscorlib collections (System.Collections, System.Collections.Generic) and System.String. A read of another class's
    // static runs that class's type initializer, so that initializer must pass the type initializer rule too (strict
    // statics, always on). Anything else: fix-up (EA builds it inside its own call, as without our reader). Unreadable IL,
    // and a token the game's mscorlib cannot resolve without a generic context (its Module.Resolve* take the token only),
    // count as unsafe.
    //
    // Level ([PagedLots] CtorRules, 1..5, cumulative; docs/035 §10):
    //   1 the rules above (default)
    //   2 + RuntimeHelpers.InitializeArray and Type.GetTypeFromHandle (array literal, typeof: write nothing outside the
    //       new array) and System.dll's System.Collections.Generic (Queue<T> and the like) as mscorlib's collections
    //   3 + own delegates: "ldarg.0; ldftn <chain method>; newobj <delegate>.ctor; stfld <chain instance field>"
    //   4 + adapters: the parameterless constructors of the reviewed generic helpers (Reviewed), a parameterless virtual
    //       call on this resolved to the own class's override, call depth 8 instead of 6
    //   5 + a type initializer that has already run (Inited, the native Mono check) is no longer scanned
    // PureCallees is an offline-only rule (tools/ctor-census.ts): a non-virtual call outside the chain passes when the
    // callee and its class's type initializer pass the same scan; native calls never.
    // Detail(t) names the first refusal found (the innermost blocking instruction).
    public delegate int SrInited(Type t); // 1 its type initializer has run, 0 not yet, -1 unknown (= not run)

    public static class SrCtorCensus
    {
        static readonly Dictionary<KeyValuePair<MethodBase, Type>, string> sMemo = new Dictionary<KeyValuePair<MethodBase, Type>, string>(); // null = safe
        static readonly Dictionary<Type, string> sTypes = new Dictionary<Type, string>(), sDetail = new Dictionary<Type, string>();
        public static int Checked, Unsafe, InitYes, InitNo, InitUnknown;
        public static int Level = 1;
        public static bool PureCallees;
        public static SrInited Inited;
        // level 4: generic helpers whose parameterless constructor only builds collections (reviewed, docs/035 §10.2; the
        // token-only Module.ResolveMethod cannot resolve their generic member references). tools/ctor-census.ts proves
        // each one with a generic-context resolve on every saved instantiation.
        public static readonly string[] Reviewed = { "Sims3.Gameplay.Utilities.ListSorted`1", "Sims3.Gameplay.Utilities.GenericManager`3",
            "Sims3.Gameplay.Socializing.ForgetfulList`1" }; // PairedListDictionary`2 failed the review (its constructor can build an ArgumentOutOfRangeException)
        // offline only: resolve member tokens with the declaring type's generic arguments (the self-check of Reviewed)
        public static bool GenericContext;
        static MethodInfo sResolve3;

        public static void Reset() { sMemo.Clear(); sTypes.Clear(); sDetail.Clear(); Checked = Unsafe = InitYes = InitNo = InitUnknown = 0; }
        public static void SetLevel(int level, bool pureCallees) { Reset(); Level = level < 1 ? 1 : level > 5 ? 5 : level; PureCallees = pureCallees; }

        // null = safe to construct early, else the reason
        public static string Why(Type t, ConstructorInfo ctor)
        {
            if (t == null) return null;
            string w;
            if (sTypes.TryGetValue(t, out w)) return w;
            Checked++;
            w = null;
            string d = null;
            for (Type b = t; b != null && b != typeof(object) && w == null; b = b.BaseType)
            {
                ConstructorInfo ti = b.TypeInitializer;
                if (ti != null && !Ran(b) && (d = Safe(ti, t, b, 0)) != null) w = "type initializer of " + b.Name;
            }
            if (w == null && ctor != null && (d = Safe(ctor, t, null, 0)) != null) w = "constructor";
            if (w != null) { Unsafe++; sDetail[t] = d; }
            sTypes[t] = w;
            return w;
        }

        // the first refusal behind Why(t) (null when safe or not checked)
        public static string Detail(Type t) { string d; return t != null && sDetail.TryGetValue(t, out d) ? d : null; }

        // offline: one constructor alone (the Reviewed self-check)
        public static string CheckCtor(ConstructorInfo c) { return Safe(c, c.DeclaringType, null, 0); }

        public static string Name(MethodBase m) { Type d = m.DeclaringType; return (d == null ? "" : d.Namespace + "." + d.Name + ".") + m.Name; }
        static bool Native(MethodBase m) { return (m.GetMethodImplementationFlags() & MethodImplAttributes.InternalCall) != 0 || (m.Attributes & MethodAttributes.PinvokeImpl) != 0; }

        // level 5: the type initializer of t has already run (it cannot run again, so moving it early is a no-op)
        static bool Ran(Type t)
        {
            if (Level < 5) return false;
            int r = -1;
            try { if (Inited != null) r = Inited(t); } catch (Exception) { r = -1; }
            if (r == 1) InitYes++; else if (r == 0) InitNo++; else InitUnknown++;
            return r == 1;
        }

        static bool InChain(Type t, Type d)
        {
            if (d == null) return false;
            Type dd = d.IsGenericType ? d.GetGenericTypeDefinition() : d;
            for (Type b = t; b != null; b = b.BaseType) { Type bb = b.IsGenericType ? b.GetGenericTypeDefinition() : b; if (bb == dd) return true; }
            return false;
        }
        static bool Allowed(Type d)
        {
            if (d == null) return false;
            if (d == typeof(string)) return true;
            if (Level >= 2 && d.Assembly == typeof(Queue<>).Assembly && d.Namespace == "System.Collections.Generic") return true;
            return d.Assembly == typeof(object).Assembly && (d.Namespace == "System.Collections" || d.Namespace == "System.Collections.Generic");
        }
        static bool Intrinsic(MethodBase t)
        {
            return Level >= 2 && t.DeclaringType != null && t.DeclaringType.Assembly == typeof(object).Assembly
                && (t.Name == "InitializeArray" && t.DeclaringType.FullName == "System.Runtime.CompilerServices.RuntimeHelpers"
                    || t.Name == "GetTypeFromHandle" && t.DeclaringType == typeof(Type));
        }
        static bool IsReviewed(MethodBase m)
        {
            if (Level < 4 || !m.IsConstructor || m.IsStatic || m.GetParameters().Length != 0) return false;
            Type d = m.DeclaringType;
            return d != null && d.IsGenericType && Array.IndexOf(Reviewed, d.GetGenericTypeDefinition().FullName) >= 0;
        }

        static MethodBase ResolveMethod(MethodBase m, int token)
        {
            try { return m.Module.ResolveMethod(token); } catch (Exception) { if (!GenericContext) return null; }
            return (MethodBase)ResolveWith(m, "ResolveMethod", token);
        }
        static FieldInfo ResolveField(MethodBase m, int token)
        {
            try { return m.Module.ResolveField(token); } catch (Exception) { if (!GenericContext) return null; }
            return (FieldInfo)ResolveWith(m, "ResolveField", token);
        }
        // Module.Resolve*(token, typeArgs, methodArgs) by reflection: the game's mscorlib may not have it (offline use only)
        static object ResolveWith(MethodBase m, string name, int token)
        {
            try
            {
                MethodInfo r = name == "ResolveMethod" ? sResolve3 : null;
                if (r == null) r = typeof(Module).GetMethod(name, new Type[] { typeof(int), typeof(Type[]), typeof(Type[]) });
                if (r == null) return null;
                if (name == "ResolveMethod") sResolve3 = r;
                Type[] ta = m.DeclaringType != null && m.DeclaringType.IsGenericType ? m.DeclaringType.GetGenericArguments() : null;
                Type[] ma = m.IsGenericMethod ? m.GetGenericArguments() : null;
                return r.Invoke(m.Module, new object[] { token, ta, ma });
            }
            catch (Exception) { return null; }
        }

        // level 3: "ldarg.0; ldftn <chain method>; newobj <delegate>.ctor; stfld <chain instance field>" only binds a delegate to
        // this object and keeps it in its own field (nothing runs, nothing outside sees it). p is just past the ldftn opcode;
        // returns the offset after the newobj (the stfld is scanned as usual), or 0.
        static int OwnDelegate(MethodBase m, byte[] il, int p, Type own)
        {
            if (p < 3 || il[p - 3] != 0x02 || p + 14 > il.Length || il[p + 4] != 0x73 || il[p + 9] != 0x7D) return 0;
            MethodBase f = ResolveMethod(m, BitConverter.ToInt32(il, p)), c = ResolveMethod(m, BitConverter.ToInt32(il, p + 5));
            FieldInfo fi = ResolveField(m, BitConverter.ToInt32(il, p + 10));
            if (f == null || c == null || fi == null || !InChain(own, f.DeclaringType) || !typeof(Delegate).IsAssignableFrom(c.DeclaringType)
                || fi.IsStatic || !InChain(own, fi.DeclaringType)) return 0;
            return p + 9;
        }

        // level 4: a parameterless virtual call on this (ldarg.0 right before it) runs the own class's override
        static MethodBase OwnOverride(MethodBase t, Type own)
        {
            MethodInfo v = t as MethodInfo;
            if (v == null || v.GetParameters().Length != 0) return null;
            MethodInfo bd = v.GetBaseDefinition();
            for (Type b = own; b != null; b = b.BaseType)
            {
                MethodInfo mi = b.GetMethod(v.Name, BindingFlags.DeclaredOnly | BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic, null, Type.EmptyTypes, null);
                if (mi != null && mi.IsVirtual && mi.GetBaseDefinition() == bd) return mi.IsAbstract ? null : mi;
            }
            return null;
        }

        // own: the type being built; cctorOf: the declaring type when m is a type initializer (its own statics may be set)
        // null = safe, else the first refusal. The memo is per (method, own): chain and override decisions depend on own.
        static string Safe(MethodBase m, Type own, Type cctorOf, int depth)
        {
            string r;
            KeyValuePair<MethodBase, Type> k = new KeyValuePair<MethodBase, Type>(m, own);
            if (cctorOf == null && sMemo.TryGetValue(k, out r)) return r;
            int max = Level >= 4 ? 8 : 6;
            if (depth > max) return "call depth over " + max + " at " + Name(m);
            if (IsReviewed(m)) return null;
            if (cctorOf == null) sMemo[k] = "recursive call " + Name(m); // a cycle counts as unsafe until proven
            r = Scan(m, own, cctorOf, depth);
            if (cctorOf == null) sMemo[k] = r;
            return r;
        }

        // a type initializer that touching class d (static read or call) would run; null = none, already run, or safe
        static string Cctor(Type d, Type own, Type cctorOf, int depth)
        {
            if (d == null || d == cctorOf || InChain(own, d) || Allowed(d)) return null;
            ConstructorInfo ti = d.TypeInitializer;
            if (ti == null || Ran(d)) return null;
            string w = Safe(ti, d, d, depth + 1);
            return w == null ? null : "type initializer of " + d.Namespace + "." + d.Name + ": " + w;
        }

        static string Scan(MethodBase m, Type own, Type cctorOf, int depth)
        {
            byte[] il;
            if (Native(m)) return "native call " + Name(m);
            try { MethodBody body = m.GetMethodBody(); il = body == null ? null : body.GetILAsByteArray(); } catch (Exception) { il = null; }
            if (il == null) return "no IL body " + Name(m);
            int prevOp = -1, curOp = -1;                                              // previous and current opcode (0x100 | second byte for 0xFE)
            for (int p = 0; p < il.Length; )
            {
                int op = il[p++], arg = 0;
                prevOp = curOp; curOp = op == 0xFE && p < il.Length ? 0x100 | il[p] : op;
                if (op == 0xFE)
                {
                    if (p >= il.Length) return "IL truncated in " + Name(m);
                    int o2 = il[p++];
                    if (o2 == 0x06 && Level >= 3) { int q = OwnDelegate(m, il, p, own); if (q > 0) { p = q; continue; } }
                    if (o2 == 0x06 || o2 == 0x07) return "delegate in " + Name(m);     // ldftn, ldvirtftn: a delegate
                    arg = o2 >= 0x09 && o2 <= 0x0E ? 2 : o2 == 0x12 || o2 == 0x19 ? 1 : o2 == 0x15 || o2 == 0x16 || o2 == 0x1C ? 4 : 0;
                    p += arg; continue;
                }
                if (op == 0x80 || op == 0x7F || op == 0x7E)                           // stsfld, ldsflda, ldsfld
                {
                    if (p + 4 > il.Length) return "IL truncated in " + Name(m);
                    FieldInfo fi = ResolveField(m, BitConverter.ToInt32(il, p));
                    if (fi == null) return "unresolved field token in " + Name(m);
                    string fn = fi.DeclaringType == null ? fi.Name : fi.DeclaringType.Namespace + "." + fi.DeclaringType.Name + "." + fi.Name;
                    if (op == 0x7F) return "static field address " + fn + " in " + Name(m);
                    if (op == 0x80 && (cctorOf == null || fi.DeclaringType != cctorOf)) return "static store " + fn + " in " + Name(m); // a type initializer may set its own statics only
                    if (op == 0x7E) { string w = Cctor(fi.DeclaringType, own, cctorOf, depth); if (w != null) return w; }
                    p += 4; continue;
                }
                if (op == 0x27 || op == 0x29) return "indirect call in " + Name(m);  // jmp, calli
                if (op == 0x28 || op == 0x6F || op == 0x73)                           // call, callvirt, newobj
                {
                    if (p + 4 > il.Length) return "IL truncated in " + Name(m);
                    // ldarg.0 right before the callvirt. shortcut: a branch landing on the callvirt with another receiver is not
                    // traced (no such branch in the constructors the census passes today, docs/035 §10.2); trace stacks if one appears
                    bool onThis = op == 0x6F && prevOp == 0x02;
                    MethodBase t = ResolveMethod(m, BitConverter.ToInt32(il, p));
                    p += 4;
                    if (t == null) return "unresolved method token in " + Name(m);
                    Type d = t.DeclaringType;
                    if (d == typeof(object) && t.IsConstructor) continue;
                    if (Allowed(d) || Intrinsic(t)) continue;
                    if (t.IsVirtual && !t.IsFinal)
                    {
                        MethodBase o = Level >= 4 && onThis && InChain(own, d) ? OwnOverride(t, own) : null;
                        if (o == null) return "virtual call " + Name(t);
                        t = o; d = o.DeclaringType;
                    }
                    string w;
                    if (InChain(own, d)) w = Safe(t, own, null, depth + 1);
                    else if (!PureCallees || Native(t)) w = (Native(t) ? "native call " : "call outside the chain ") + Name(t);
                    else w = Cctor(d, own, cctorOf, depth) ?? Safe(t, d, null, depth + 1);
                    if (w != null) return w;
                    continue;
                }
                if (op == 0x45) { if (p + 4 > il.Length) return "IL truncated in " + Name(m); p += 4 + 4 * BitConverter.ToInt32(il, p); continue; }
                p += op >= 0x0E && op <= 0x13 || op == 0x1F || op >= 0x2B && op <= 0x37 || op == 0xDE ? 1
                   : op == 0x21 || op == 0x23 ? 8
                   : op == 0x20 || op == 0x22 || op >= 0x38 && op <= 0x44 || op >= 0x70 && op <= 0x75 || op == 0x79 || op >= 0x7B && op <= 0x81
                     || op == 0x8C || op == 0x8D || op == 0x8F || op >= 0xA3 && op <= 0xA5 || op == 0xC2 || op == 0xC6 || op == 0xD0 || op == 0xDD ? 4 : 0;
            }
            return null;
        }
    }

    public interface ISrBinder
    {
        void Bind(SrClass c, int index, int version);          // classes stage, sim thread
        void Keys(uint[] type, uint[] group, ulong[] inst);    // header stage
        object Key(int index);                                 // boxed key of the table
        object DefaultKey();
        Type KeyType { get; }
        void FixPrecreate(int record);                         // Finish: EA's per-record code on the shared tables
        void FixCreate(int record);
        object FixResolve(int record);                         // EA's reference read of a record (precreate retry included)
    }

    public sealed class ScriptStreamReader
    {
        public const int SHeader = 0, SClasses = 1, SValidate = 2, SPrecreate = 3, SCreate = 4, SReady = 5, SDone = 6, SFallback = 7;
        public static readonly string[] StageNames = { "header", "classes", "validate", "precreate", "create", "ready", "done", "fallback" };
        const byte StOurs = 1, StFix = 2, StDeferred = 3;
        const int MPre = 0, MRef = 1, MSkip = 3;
        static readonly object Unres = new object();             // a reference to a fix-up record not built yet

        readonly byte[] b; readonly ISrBinder bind; readonly SrClock clock;
        int p, lim;
        public int Stage, Version, N, ClassCount, Cursor;
        public SrClass[] Classes;
        public object[][] Tables; public int[][] Offsets;       // EA's layout: 256 per sub-table, offset -1 = created
        int[] start, end; byte[] st; bool[] pending;
        int keyCount, clsTab, offTab, keyTab;
        // patches: owner record, field index (or -1 - element index), target record; grouped by owner after create
        readonly List<int> pOwner = new List<int>(), pSlot = new List<int>(), pTarget = new List<int>();
        Dictionary<int, List<int>> pByOwner;
        // sensitive references found by validation: (record, target, context 1 = unpatchable, 2 = dictionary entry)
        readonly List<int> sRec = new List<int>(), sTarget = new List<int>(), sCtx = new List<int>();
        bool[] dictFix;

        // results and counters
        public string Why; public int WhyRecord = -1;            // fallback reason, first record concerned
        public int FailStage = -1;                              // stage the fallback came from (>= SPrecreate: constructors already ran)
        public int FixRecords, Deferred, Patches, Swallowed, Steps, Units;
        public long[] StageUs = new long[8]; public long MaxStepUs;
        public int[] KindCount = new int[10];

        public ScriptStreamReader(byte[] bytes, ISrBinder binder, SrClock clk) { b = bytes; bind = binder; clock = clk; }

        public bool Busy { get { return Stage < SReady; } }

        // Up to k units, and no new unit once budgetUs has passed (at least one unit per call). False when done.
        public bool Step(int k, long budgetUs)
        {
            if (!Busy) return false;
            long t0 = clock(), t = t0, begin = t0;
            int s0 = Stage, done = 0;
            try
            {
                while (Stage < SReady && done < k && (done == 0 || t - begin < budgetUs))
                {
                    Unit(); done++; t = clock();
                    if (Stage != s0) { StageUs[s0] += t - t0; t0 = t; s0 = Stage; }
                }
            }
            catch (SrUnknown e) { Fail(e.Message, e.Record); }
            catch (Exception e) { Fail("reader fault " + e.GetType().Name + " in stage " + StageNames[s0] + " at unit " + Cursor, -1); }
            StageUs[s0] += t - t0; Steps++; Units += done;
            long d = clock() - begin; if (d > MaxStepUs) MaxStepUs = d;
            return Busy;
        }

        void Fail(string why, int rec) { Why = why; WhyRecord = rec; FailStage = Stage; Stage = SFallback; }

        sealed class SrUnknown : Exception { public readonly int Record; public SrUnknown(string m, int r) : base(m) { Record = r; } }
        SrUnknown Unknown(string what) { return new SrUnknown(what, Cursor); }

        void Unit()
        {
            switch (Stage)
            {
                case SHeader: Header(); Stage = ClassCount > 0 ? SClasses : SValidate; Cursor = 0; if (Stage == SValidate && N == 0) Stage = SReady; return;
                case SClasses: ClassAt(Cursor); if (++Cursor == ClassCount) { Stage = SValidate; Cursor = 0; if (N == 0) Stage = SReady; } return;
                case SValidate: Validate(Cursor); if (++Cursor == N) { AfterValidate(); if (Stage == SValidate) { Stage = SPrecreate; Cursor = N - 1; } } return;
                case SPrecreate: if (st[Cursor] != StFix) Guard(Cursor, true); if (--Cursor < 0) { Stage = SCreate; Cursor = N - 1; } return;
                case SCreate: if (st[Cursor] == StOurs) Guard(Cursor, false); if (--Cursor < 0) { GroupPatches(); Stage = SReady; } return;
            }
        }

        // ---- byte cursor (little-endian, as the game's stream calls read on x86) ----
        void Need(int k) { if (k < 0 || p + k > lim) throw Unknown("record overruns its extent by " + (p + k - lim) + " bytes"); }
        byte U8() { Need(1); return b[p++]; }
        int I32() { Need(4); p += 4; return BitConverter.ToInt32(b, p - 4); }
        uint CUint() { uint v = 0; byte x; do { x = U8(); v = (v << 7) | (uint)(x & 0x7F); } while ((x & 0x80) != 0); return v; }
        int CInt() { int v = 0, m = -1; byte x; do { x = U8(); v = (v << 7) | (x & 0x7F); m <<= 7; } while ((x & 0x80) != 0); m >>= 1; return (v + m) ^ m; }
        int BrokenCInt() { int v = 0, m = -1; for (;;) { byte x = U8(); v = (v << 7) | (x & 0x7F); m <<= 7; if ((x & 0x80) == 0) break; Need(3); p += 3; } m >>= 1; return (v + m) ^ m; }
        string Str()
        {   // .NET BinaryWriter length prefix (7-bit groups, low first), then UTF-8 bytes
            int len = 0, sh = 0; byte x;
            do { x = U8(); if (sh > 28) throw Unknown("string length prefix"); len |= (x & 0x7F) << sh; sh += 7; } while ((x & 0x80) != 0);
            Need(len); p += len; return Encoding.UTF8.GetString(b, p - len, len);
        }
        static int PrimSize(int c)
        {
            switch (c) { case 2: case 3: case 11: return 1; case 8: case 13: return 2; case 9: case 12: case 14: return 4; case 5: case 7: case 10: case 15: return 8; }
            return 0; // 4 Char (UTF-8 read, not mapped) and 6 Decimal: fall back
        }
        object Prim(int c)
        {
            Need(PrimSize(c));
            int q = p; p += PrimSize(c);
            switch (c)
            {
                case 2: return b[q] != 0;
                case 3: return b[q];
                case 5: return new DateTime(BitConverter.ToInt64(b, q));
                case 7: return BitConverter.ToDouble(b, q);
                case 8: return BitConverter.ToInt16(b, q);
                case 9: return BitConverter.ToInt32(b, q);
                case 10: return BitConverter.ToInt64(b, q);
                case 11: return (sbyte)b[q];
                case 12: return BitConverter.ToSingle(b, q);
                case 13: return BitConverter.ToUInt16(b, q);
                case 14: return BitConverter.ToUInt32(b, q);
                case 15: return BitConverter.ToUInt64(b, q);
            }
            throw Unknown("primitive code " + c);
        }
        static Type PrimType(int c)
        {
            switch (c)
            {
                case 2: return typeof(bool); case 3: return typeof(byte); case 4: return typeof(char); case 5: return typeof(DateTime); case 6: return typeof(decimal);
                case 7: return typeof(double); case 8: return typeof(short); case 9: return typeof(int); case 10: return typeof(long); case 11: return typeof(sbyte);
                case 12: return typeof(float); case 13: return typeof(ushort); case 14: return typeof(uint); case 15: return typeof(ulong);
            }
            return null;
        }

        // ---- header and class table ----
        void Header()
        {
            p = 0; lim = b.Length;
            Version = I32();
            if (Version < 1280 || Version >= 1536) throw Unknown("version " + Version + " (only 1280..1535 mapped)");
            if (I32() != 1397375567) throw Unknown("tag");
            ClassCount = I32(); N = I32(); clsTab = I32(); offTab = I32(); keyTab = I32();
            if (ClassCount < 0 || N < 0 || N > (b.Length >> 2) || ClassCount > b.Length) throw Unknown("counts");
            foreach (int t in new int[] { clsTab, offTab, keyTab }) if (t < 28 || t > b.Length) throw Unknown("table offset");
            if ((long)offTab + 4L * N > b.Length) throw Unknown("offset table");
            p = keyTab; keyCount = I32();
            if (keyCount < 0 || (long)keyTab + 4 + 16L * keyCount > b.Length) throw Unknown("resource key table");
            uint[] kt = new uint[keyCount], kg = new uint[keyCount]; ulong[] ki = new ulong[keyCount];
            for (int i = 0; i < keyCount; i++) { kt[i] = (uint)I32(); kg[i] = (uint)I32(); ki[i] = BitConverter.ToUInt64(b, p); p += 8; }
            bind.Keys(kt, kg, ki);
            int subs = (N + 255) >> 8;
            Tables = new object[subs][]; Offsets = new int[subs][];
            for (int i = 0; i < subs; i++) { Tables[i] = new object[256]; Offsets[i] = new int[256]; }
            start = new int[N]; end = new int[N]; st = new byte[N]; pending = new bool[N]; dictFix = new bool[N];
            for (int i = 0; i < N; i++)
            {
                int o = BitConverter.ToInt32(b, offTab + 4 * i);
                if (o < 28 || o >= b.Length) throw new SrUnknown("record offset", i);
                start[i] = o; Offsets[i >> 8][i & 0xFF] = o;
            }
            // a record runs to the next record start, the last one to the first table after it
            int[] order = new int[N]; for (int i = 0; i < N; i++) order[i] = i;
            Array.Sort((int[])start.Clone(), order);
            for (int k = 0; k < N; k++)
            {
                int r = order[k], s = start[r], e = k + 1 < N ? start[order[k + 1]] : int.MaxValue;
                foreach (int t in new int[] { clsTab, offTab, keyTab }) if (t > s && t < e) e = t;
                if (e == int.MaxValue) e = b.Length;
                if (e == s) throw new SrUnknown("two records at one offset", r);
                end[r] = e;
            }
            Classes = new SrClass[ClassCount];
            p = clsTab;
        }

        SrType Enc()
        {
            SrType t = new SrType(); t.Tag = U8();
            switch (t.Tag)
            {
                case 0: case 4: t.Name = Str(); return t;
                case 1: case 2: case 3: t.Inner = Enc(); return t;
            }
            if ((t.Tag & 0xF0) == 0x10) { t.Inner = Enc(); return t; }
            if ((t.Tag & 0xF0) == 0x20) { t.Inner = Enc(); t.Args = new SrType[(t.Tag & 0xF) + 1]; for (int i = 0; i < t.Args.Length; i++) t.Args[i] = Enc(); return t; }
            throw Unknown("class table: type tag " + t.Tag);
        }

        void ClassAt(int i)
        {
            lim = b.Length;
            SrClass c = new SrClass(); c.Start = p;
            c.Enc = Enc(); c.Name = c.Enc.ToString();
            int nf = CInt();
            if (nf > 0x10000) throw Unknown("class " + i + " field count " + nf);
            if (nf >= 0)
            {
                c.FieldNames = new string[nf]; c.FieldCodes = new byte[nf];
                for (int f = 0; f < nf; f++) { c.FieldNames[f] = Str(); c.FieldCodes[f] = U8(); }
            }
            int after = p;
            bind.Bind(c, i, Version);
            if (c.Kind > SrClass.KFix) throw Unknown("binder kind " + c.Kind);
            Classes[i] = c; p = after;
        }

        SrClass Cls(int i) { if (i < 0 || i >= ClassCount) throw Unknown("class index " + i); return Classes[i]; }

        // ---- validate: parse only, classify; unknown throws ----
        int curRec; bool curFix;

        void Validate(int r)
        {
            curRec = r; curFix = false; p = start[r]; lim = end[r];
            byte code = U8();
            if (code == 20 || code == 24) curFix = true;
            else if (code == 16)
            {
                SrClass c = Cls(I32());
                if (c.Kind == SrClass.KFix) curFix = true; else Body(c, true, 0);
            }
            else if (code == 1) throw Unknown("a record that is a bare reference");
            else Scan(code, 0);
            if (!curFix && p != lim) throw Unknown("record ends " + (lim - p) + " bytes before its extent");
            st[r] = curFix ? StFix : StOurs;
            if (curFix) FixRecords++;
            else if (code == 16) KindCount[Classes[BitConverter.ToInt32(b, start[r] + 1)].Kind]++;
        }

        // ctx: 0 = a slot we can patch (field of a reference-type record, array element), 1 = a slot we cannot patch
        // (inside a value type), 2 = a dictionary entry
        void Body(SrClass c, bool top, int ctx)
        {
            switch (c.Kind)
            {
                case SrClass.KString: if (!top) { curFix = true; p = lim; return; } Str(); return;
                case SrClass.KList: case SrClass.KQueue: case SrClass.KStack: case SrClass.KArrayList:
                    if (!top) { curFix = true; p = lim; return; }
                    Ref(0); return;
                case SrClass.KDict:
                    if (!top) { curFix = true; p = lim; return; }
                    for (uint k = CUint(); k > 0 && !curFix; k--) { Scan(c.KeyCode, 2); Scan(c.ValCode, 2); }
                    return;
                case SrClass.KFix: curFix = true; p = lim; return;
            }
            // no field list (count -1): EA builds nothing for such a record and ignores its bytes
            if (c.FieldNames == null) { if (!top) throw Unknown("inline class " + c.Name + " without a field list"); p = lim; return; }
            int fctx = (c.Kind == SrClass.KValue || !top) ? 1 : ctx;
            for (int f = 0; f < c.FieldCodes.Length && !curFix; f++) Scan(c.FieldCodes[f], fctx);
        }

        void Ref(int ctx)
        {
            int v = I32();
            if (v < 0 || v > N) throw Unknown("reference " + v + " out of range");
            if (v != 0 && ctx != 0) { sRec.Add(curRec); sTarget.Add(v - 1); sCtx.Add(ctx); }
        }

        void Scan(int code, int ctx)
        {
            if (curFix) return;
            switch (code)
            {
                case 0: return;
                case 1: Ref(ctx); return;
                case 16: Body(Cls(I32()), false, 1); return;
                case 17:
                    {
                        int len = I32(); int ptc;
                        ElemScan(out ptc);
                        if (len < 0) throw Unknown("array length " + len);
                        int ps = PrimSize(ptc);
                        if (ps > 0) { Need(len * ps); p += len * ps; return; }
                        for (int k = 0; k < len && !curFix; k++) Scan(ptc, ctx == 0 ? 0 : 1);
                        return;
                    }
                case 18: { int i = (int)CUint(); Cls(i); return; }
                case 26: { int i = (int)CUint(); if (i != 0) Cls(i - 1); return; }
                case 19: case 22:
                    {
                        int len = code == 22 ? (int)CUint() : BrokenCInt();
                        if (len < 0) throw Unknown("protected length " + len);
                        Need(len);
                        int stop = p + len, l0 = lim; lim = stop;
                        Scan(16, 1);
                        lim = l0;
                        if (!curFix && p != stop) throw Unknown("protected body ends " + (stop - p) + " bytes early");
                        p = stop; return;
                    }
                case 20: case 24: curFix = true; p = lim; return;
                case 21: case 23:
                    {
                        Cls(code == 23 ? CInt() : BrokenCInt());
                        int bc = U8();
                        if (bc != 3 && bc != 8 && bc != 9 && bc != 10 && bc != 11 && bc != 13 && bc != 14 && bc != 15) throw Unknown("enum base code " + bc);
                        Need(PrimSize(bc)); p += PrimSize(bc); return;
                    }
                case 25: I32(); return;
            }
            int s = PrimSize(code);
            if (s == 0) throw Unknown("type code " + code);
            Need(s); p += s;
        }

        void ElemScan(out int ptc)
        {
            ptc = U8();
            switch (ptc)
            {
                case 16: Cls(I32()); ptc = 1; return;
                case 17: { int x; ElemScan(out x); ptc = 1; return; }
                case 23: Cls(CInt()); return;
                case 21: Cls(BrokenCInt()); return;
                case 18: case 25: case 26: return;
                case 4: case 6: throw Unknown("array of code " + ptc);
            }
            if (PrimSize(ptc) == 0) { if (ptc != 0 && ptc != 1 && ptc != 19 && ptc != 22 && ptc != 20 && ptc != 24) throw Unknown("array element code " + ptc); }
        }

        bool IsValueRecord(int j)
        {
            if (st[j] == 0) return false;
            int q = start[j]; byte code = b[q];
            if (code == 16 || code == 19 || code == 22) { if (code != 16) return true; SrClass c = Classes[BitConverter.ToInt32(b, q + 1)]; return c.Kind == SrClass.KValue; }
            return code >= 2 && code <= 15 || code == 21 || code == 23 || code == 25;
        }

        void AfterValidate()
        {
            for (int i = 0; i < sRec.Count; i++)
            {
                int r = sRec[i], j = sTarget[i];
                if (st[r] != StOurs) continue;
                if (sCtx[i] == 1 && st[j] == StFix) { Why = "record " + r + " holds a reference to fix-up record " + j + " inside a value type"; WhyRecord = r; FailStage = Stage; Stage = SFallback; return; }
                if (sCtx[i] == 2 && st[j] == StFix) dictFix[r] = true;
            }
            for (int i = 0; i < sRec.Count; i++)
            {
                int r = sRec[i], j = sTarget[i];
                if (sCtx[i] == 2 && dictFix[r] && j < r && st[j] == StOurs && IsValueRecord(j))
                { Why = "dictionary record " + r + " waits for a fix-up and copies value record " + j; WhyRecord = r; FailStage = Stage; Stage = SFallback; return; }
            }
            sRec.Clear(); sTarget.Clear(); sCtx.Clear();
        }

        // ---- the two passes ----
        object Tab(int i) { return Tables[i >> 8][i & 0xFF]; }
        void SetTab(int i, object v) { Tables[i >> 8][i & 0xFF] = v; }
        int Off(int i) { return Offsets[i >> 8][i & 0xFF]; }

        // EA swallows any exception of one record in each pass; so do we, and count it
        void Guard(int r, bool pre)
        {
            try { if (pre) PrecreateRec(r); else CreateRec(r); }
            catch (SrUnknown) { throw; }
            catch (Exception) { Swallowed++; }
        }

        void PrecreateRec(int r)
        {
            if (Tab(r) != null || Off(r) < 0) return;
            p = start[r]; lim = end[r];
            SetTab(r, Pre(U8()));
        }

        object Pre(int code)
        {
            switch (code)
            {
                case 0: return null;
                case 16:
                    {
                        SrClass c = Cls(I32());
                        switch (c.Kind)
                        {
                            case SrClass.KString: return Str();
                            case SrClass.KList: case SrClass.KQueue: case SrClass.KStack: case SrClass.KArrayList: case SrClass.KDict:
                                return Activator.CreateInstance(c.Type);
                        }
                        return Construct(c);
                    }
                case 17:
                    {
                        int len = I32(); int ptc;
                        Type et = Elem(out ptc);
                        return et == null ? null : Array.CreateInstance(et, len);
                    }
                case 18: return Cls((int)CUint()).Type;
                case 26: { int i = (int)CUint(); return i == 0 ? null : Cls(i - 1).Type; }
                case 19: case 22:
                    {
                        int len = code == 22 ? (int)CUint() : BrokenCInt();
                        int stop = p + len; object o = null;
                        if (len >= 0) o = Pre(16); // the body is a class index and fields, no type code
                        p = stop; return o;
                    }
                case 21: case 23: return EnumVal(code, MPre);
                case 25: return bind.DefaultKey();
            }
            return Prim(code);
        }

        object Construct(SrClass c)
        {   // EA: persistable value type -> a default box; persistable class with a parameterless constructor -> it; a throw -> null
            if (!c.Persistable) return null;
            try
            {
                if (c.Kind == SrClass.KValue || (c.Type != null && c.Type.IsValueType)) return Array.CreateInstance(c.Type, 1).GetValue(0);
                return c.Ctor != null ? c.Ctor.Invoke(null) : null;
            }
            catch (Exception) { return null; }
        }

        Type Elem(out int ptc)
        {
            ptc = U8();
            switch (ptc)
            {
                case 16: { Type t = Cls(I32()).Type; ptc = 1; return t; }
                case 17: { int x; Type t = Elem(out x); ptc = 1; return t == null ? null : Array.CreateInstance(t, 0).GetType(); }
                case 23: return Cls(CInt()).Type;
                case 21: return Cls(BrokenCInt()).Type;
                case 18: case 26: return typeof(Type);
                case 25: return bind.KeyType;
            }
            return PrimType(ptc);
        }

        object EnumVal(int code, int mode)
        {
            SrClass c = Cls(code == 23 ? CInt() : BrokenCInt());
            int bc = U8();
            object v = Prim(bc);
            if (c.Type == null || mode == MSkip) return v;
            return Enum.ToObject(c.Type, v);
        }

        void CreateRec(int r)
        {
            if (Off(r) < 0) return;
            Offsets[r >> 8][r & 0xFF] = -1;
            p = start[r]; lim = end[r];
            int code = U8();
            object obj = Tab(r);
            if (code == 16)
            {
                SrClass c = Cls(I32());
                switch (c.Kind)
                {
                    case SrClass.KString: if (obj == null) SetTab(r, Str()); return;
                    case SrClass.KList: case SrClass.KQueue: case SrClass.KStack: case SrClass.KArrayList:
                        if (obj != null && !ListRead(r, c, obj)) Defer(r);
                        return;
                    case SrClass.KDict:
                        if (obj != null && !DictRead(r, c, obj)) Defer(r);
                        return;
                }
                obj = Fields(c, obj, c.Kind == SrClass.KValue ? -2 : r);
                SetTab(r, obj);
                return;
            }
            if (code == 17) { SetTab(r, ArrayRead(r, obj)); return; }
            SetTab(r, Val(code, obj, MRef, -2, -1));
        }

        void Defer(int r) { st[r] = StDeferred; Offsets[r >> 8][r & 0xFF] = start[r]; Deferred++; }

        // An object's fields as EA's create step reads them. owner: the record a patch may name (-2 = none possible).
        object Fields(SrClass c, object obj, int owner)
        {
            if (obj == null) obj = Construct(c); // EA retries the constructor in the create pass
            if (c.FieldCodes == null) return obj;
            for (int f = 0; f < c.FieldCodes.Length; f++)
            {
                int code = c.FieldCodes[f];
                FieldInfo fi = c.Fi == null ? null : c.Fi[f];
                if (obj == null || fi == null) { Val(code, null, MSkip, -2, -1); continue; }
                object cur = null;
                try
                {
                    if (code == 16 || code == 19 || code == 22 || code == 25) cur = fi.GetValue(obj);
                    object v = Val(code, cur, MRef, owner, f);
                    if (v == Unres) continue;                     // patched in Finish
                    Assign(fi, c.Unnull[f], obj, v);
                }
                catch (SrUnknown) { throw; }
                catch (Exception) { Swallowed++; }
            }
            return obj;
        }

        static void Assign(FieldInfo fi, Type un, object obj, object v)
        {
            if (v == null) { fi.SetValue(obj, null); return; }
            if (un.IsAssignableFrom(v.GetType()) || (un.IsEnum && CoerceEnum(un, ref v))) fi.SetValue(obj, v);
        }

        static bool CoerceEnum(Type et, ref object v)
        {
            switch (Type.GetTypeCode(v.GetType()))
            {
                case TypeCode.SByte: case TypeCode.Byte: case TypeCode.Int16: case TypeCode.UInt16:
                case TypeCode.Int32: case TypeCode.UInt32: case TypeCode.Int64: case TypeCode.UInt64:
                    v = Enum.ToObject(et, v); return true;
            }
            return false;
        }

        // One value at the cursor. owner / slot: where a reference to a fix-up record goes as a patch (owner -2: nowhere).
        object Val(int code, object cur, int mode, int owner, int slot)
        {
            switch (code)
            {
                case 0: return null;
                case 1:
                    {
                        int v = I32();
                        if (v == 0) return null;
                        int j = v - 1;
                        object o = Tab(j);
                        if (o != null || mode == MSkip) return o;
                        if (st[j] == StFix)
                        {
                            if (owner < 0) throw Unknown("unpatchable reference to fix-up record " + j); // validation rules this out
                            pOwner.Add(owner); pSlot.Add(slot); pTarget.Add(j); Patches++;
                            if (slot < 0) pending[owner] = true;
                            return Unres;
                        }
                        Retry(j);
                        return Tab(j);
                    }
                case 16:
                    {
                        SrClass c = Cls(I32());
                        if (c.Kind != SrClass.KNull && c.Kind != SrClass.KPlain && c.Kind != SrClass.KValue) throw Unknown("inline " + SrClass.KindNames[c.Kind] + " class " + c.Name);
                        return Fields(c, cur, -2);
                    }
                case 17: throw Unknown("inline array");
                case 18: return Cls((int)CUint()).Type;
                case 26: { int i = (int)CUint(); return i == 0 ? null : Cls(i - 1).Type; }
                case 19: case 22:
                    {
                        int len = code == 22 ? (int)CUint() : BrokenCInt();
                        int stop = p + len;
                        if (mode != MSkip && len >= 0) cur = Val(16, cur, mode, -2, -1); // class index and fields, no type code
                        p = stop; return cur;
                    }
                case 21: case 23: return EnumVal(code, mode);
                case 25:
                    {
                        if (cur == null) cur = bind.DefaultKey();
                        int i = I32();
                        return i >= 0 && i < keyCount ? bind.Key(i) : cur;
                    }
            }
            return Prim(code);
        }

        // EA's reference read of a record not built yet: one more precreate try, unless its create already ran
        void Retry(int j) { if (Off(j) >= 0 && Tab(j) == null) { int sp = p, sl = lim; try { PrecreateRec(j); } finally { p = sp; lim = sl; } } }

        object ArrayRead(int r, object obj)
        {
            int len = I32(); int ptc;
            Type et = Elem(out ptc);
            if (et == null) { for (int k = 0; k < len; k++) Val(ptc, null, MSkip, -2, -1); return obj; }
            Array a = obj as Array;
            if (a == null || a.GetType().GetElementType() != et || a.Length != len) a = Array.CreateInstance(et, len);
            for (int k = 0; k < len; k++)
            {
                object v = Val(ptc, null, MRef, r, -1 - k);
                if (v == Unres) continue;
                try { if (v == null || et.IsAssignableFrom(v.GetType())) a.SetValue(v, k); }
                catch (Exception) { Swallowed++; }
            }
            return a;
        }

        // false = defer the record to Finish (nothing changed)
        bool ListRead(int r, SrClass c, object obj)
        {
            int v = I32();
            if (v == 0) return true;
            int j = v - 1;
            object src = Tab(j);
            if (src == null)
            {
                if (st[j] == StFix) return false;            // EA builds the source in Finish
                Retry(j); src = Tab(j);
                if (src == null) return true;
            }
            if (j > r && (st[j] == StDeferred || pending[j])) return false; // EA would copy it complete: wait for its patches
            if (!c.ElemArray.IsInstanceOfType(src)) throw new InvalidCastException(); // EA's cast; the record stops
            Array a = (Array)src;
            switch (c.Kind)
            {
                case SrClass.KList: { IList l = (IList)obj; for (int k = 0; k < a.Length; k++) l.Add(a.GetValue(k)); return true; }
                case SrClass.KArrayList: ((ArrayList)obj).AddRange(a); return true;
                case SrClass.KQueue: for (int k = 0; k < a.Length; k++) c.Adder.Invoke(obj, new object[] { a.GetValue(k) }); return true;
                case SrClass.KStack: for (int k = a.Length - 1; k >= 0; k--) c.Adder.Invoke(obj, new object[] { a.GetValue(k) }); return true;
            }
            return true;
        }

        bool DictRead(int r, SrClass c, object obj)
        {
            if (dictFix[r]) return false;                     // an entry names a fix-up record (found by validation)
            int n = (int)CUint();
            IDictionary d = (IDictionary)obj;
            for (int k = 0; k < n; k++)
            {
                object key = Val(c.KeyCode, null, MRef, -2, -1), val = Val(c.ValCode, null, MRef, -2, -1);
                if (key != null && val != null) d.Add(key, val); // a throw stops the record, as EA's cast or Add does
            }
            return true;
        }

        void GroupPatches()
        {
            pByOwner = new Dictionary<int, List<int>>();
            for (int i = 0; i < pOwner.Count; i++)
            {
                List<int> l;
                if (!pByOwner.TryGetValue(pOwner[i], out l)) pByOwner[pOwner[i]] = l = new List<int>();
                l.Add(i);
            }
        }

        // ---- Finish: inside EA's load call, sim thread; the binder's engine works on Tables / Offsets ----
        public int FinishFixPre, FinishFixCreate, FinishPatched, FinishSwallowed;
        public void Finish()
        {
            if (Stage != SReady) throw new InvalidOperationException("Finish in stage " + StageNames[Stage]);
            for (int r = N - 1; r >= 0; r--)
                if (st[r] == StFix) { try { bind.FixPrecreate(r); FinishFixPre++; } catch (Exception) { FinishSwallowed++; } }
            for (int r = N - 1; r >= 0; r--)
            {
                if (st[r] == StFix || st[r] == StDeferred) { try { bind.FixCreate(r); FinishFixCreate++; } catch (Exception) { FinishSwallowed++; } continue; }
                List<int> l;
                if (pByOwner == null || !pByOwner.TryGetValue(r, out l)) continue;
                object owner = Tab(r);
                SrClass c = b[start[r]] == 16 ? Classes[BitConverter.ToInt32(b, start[r] + 1)] : null;
                foreach (int i in l)
                {
                    try
                    {
                        object v = bind.FixResolve(pTarget[i]);
                        int slot = pSlot[i];
                        if (slot >= 0) Assign(c.Fi[slot], c.Unnull[slot], owner, v);
                        else { Array a = (Array)owner; if (v == null || a.GetType().GetElementType().IsAssignableFrom(v.GetType())) a.SetValue(v, -1 - slot); }
                        FinishPatched++;
                    }
                    catch (Exception) { FinishSwallowed++; }
                }
            }
            Stage = SDone;
        }

        public int Status(int r) { return st[r]; }
    }
}
