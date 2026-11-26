// Offline self-check of mods/atlas/src/StreamReader.cs (docs/035 §5). Built and run by tools/stream-reader-check.ts with
// the .NET Framework compiler; no game DLL is referenced, so nothing of EA's runs here.
//   synthetic   streams written from the format (marked synthetic in the output), read by our reader and by RefModel,
//               a plain recursive model of EA's two passes written from docs/035 §3; graphs compared record by record
//   real <file> recorded streams from harness saves: the validate stage over every record (structure only: offline no
//               game type resolves, so classes are matched by name)
using System;
using System.Collections;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Text;
using Atlas;

namespace T
{
    public enum Color { Red = 1, Green = 2, Blue = 7 }
    public enum Small : byte { A = 1, B = 200 }
    public struct Vec { public float X, Y; }
    public struct Key { public uint T, G; public ulong I; }
    public delegate void Cb(int x);
    public class Plain
    {
        public static int Built;
        public int A; public long B; public bool C; public double D; public string S; public Plain Next; public int[] Arr;
        public List<int> L; public Dictionary<string, int> Dict; public Color E; public Small E2; public Vec V; public Vec? NV; public object Box;
        public Type Ty; public Key K; public Cb Callback; public Blob Bl; public Queue<string> Q; public Stack<int> St; public ArrayList AL;
        public Hashtable H; public Plain[] Kids; public List<Plain> LP; public Dictionary<int, Plain> DP; public DateTime When; public Key[] Keys;
        public int Dropped; // written under another code: EA reads and drops it
        public Plain() { Built++; }
        public void Hit(int x) { A += x; }
    }
    public class Flaky { public static int Calls; public int A; public Flaky() { if (Calls++ == 0) throw new InvalidOperationException(); } } // fails once: the create pass retries
    public class Throws { public int A; public Throws() { throw new InvalidOperationException(); } }
    public class Blob { public string Text; public object Ref; } // fix-up class: its own body format (like an IPersistable)
    // constructor census cases (SrCtorCensus)
    public class CBase { public List<int> L = new List<int>(); public string S = string.Concat("a", "b"); protected void Init() { L.Add(1); } }
    public class COk : CBase { public Dictionary<int, string> D; public COk() { D = new Dictionary<int, string>(); Init(); } }
    public class CStatic { public static int N; public CStatic() { N = 1; } }
    public class CDelegate { public Cb F; public CDelegate() { F = Hit; } void Hit(int x) { } }
    public class COutside { public COutside() { Console.WriteLine(); } }
    public class CVirtual { public CVirtual() { Go(); } protected virtual void Go() { } }
    public class CCctor { static readonly List<int> sL = new List<int>(); public int A; }
    public class CCctorBad { static int sN = Seed(); static int Seed() { Console.WriteLine(); return 1; } public int A; }
    public class CReadsBad { public int A; public CReadsBad() { A = CBadHolder.X; } }       // StrictStatics: reading runs a bad type initializer
    public static class CBadHolder { public static int X = Seed(); static int Seed() { Console.WriteLine(); return 2; } }
    public class CPure { public int A; public CPure() { A = PureMath.Twice(3); } }          // PureCallees: a pure helper outside the chain
    public static class PureMath { public static int Twice(int x) { return x + x; } }
    // CtorRules levels (docs/035 §10)
    public class CTypeof { static readonly Type sT = typeof(int); public Type Get() { return sT; } }                 // 2: typeof in a type initializer
    public class CQueue { public Queue<int> Q = new Queue<int>(); }                                                // 2: System.dll collection
    public static class OtherHit { public static void Hit(int x) { } }
    public class CDelegateOut { public Cb F; public CDelegateOut() { F = OtherHit.Hit; } }                         // 3: a method outside the chain stays unsafe
    public class CVirtualBad : CVirtual { protected override void Go() { CStatic.N = 2; } }                         // 4: the own override decides
    public class CVTarget { public virtual void Run() { } }
    public class CVLocal : CVTarget { public CVLocal() { CVTarget x = this; Keep(x); x.Run(); } static void Keep(CVTarget x) { } } // 4: receiver not ldarg.0 stays unsafe
    public class CDeep { public CDeep() { M1(); } void M1() { M2(); } void M2() { M3(); } void M3() { M4(); } void M4() { M5(); } void M5() { M6(); } void M6() { M7(); } void M7() { } } // 4: depth 7
    public class CGen<TItem> { public List<TItem> L; public CGen() { L = new List<TItem>(); } }                     // 4: generic member token (reviewed list)

    // ---- the model of EA's reader (docs/035 §3): recursive, two passes; also the fix-up engine of the test binder ----
    public sealed class RefModel
    {
        public const int Pre = 0, Ref = 1, Create = 2, Skip = 3;
        public object[][] Tab; public int[][] Off; public int N, Version;
        public List<Cls> Classes = new List<Cls>(); public object[] Keys;
        readonly byte[] b; int p;
        public sealed class Cls { public Type Type; public string Name; public string[] F; public byte[] C; public FieldInfo[] Fi; public bool Fix; }
        public RefModel(byte[] bytes) { b = bytes; }

        int I32() { p += 4; return BitConverter.ToInt32(b, p - 4); }
        byte U8() { return b[p++]; }
        uint CUint() { uint v = 0; byte x; do { x = U8(); v = (v << 7) | (uint)(x & 0x7F); } while ((x & 0x80) != 0); return v; }
        int CInt() { int v = 0, m = -1; byte x; do { x = U8(); v = (v << 7) | (x & 0x7F); m <<= 7; } while ((x & 0x80) != 0); m >>= 1; return (v + m) ^ m; }
        string Str() { int len = 0, sh = 0; byte x; do { x = U8(); len |= (x & 0x7F) << sh; sh += 7; } while ((x & 0x80) != 0); p += len; return Encoding.UTF8.GetString(b, p - len, len); }

        public void Load(Func1 resolve)
        {
            p = 0; Version = I32(); I32(); int nc = I32(); N = I32(); int ct = I32(), ot = I32(), kt = I32();
            int subs = (N + 255) >> 8; Tab = new object[subs][]; Off = new int[subs][];
            for (int i = 0; i < subs; i++) { Tab[i] = new object[256]; Off[i] = new int[256]; }
            for (int i = 0; i < N; i++) Off[i >> 8][i & 0xFF] = BitConverter.ToInt32(b, ot + 4 * i);
            p = kt; int nk = I32(); Keys = new object[nk];
            for (int i = 0; i < nk; i++) { Key k; k.T = (uint)I32(); k.G = (uint)I32(); k.I = BitConverter.ToUInt64(b, p); p += 8; Keys[i] = k; }
            p = ct;
            for (int i = 0; i < nc; i++) { Cls c = new Cls(); SrType e = TypeEnc(); int nf = CInt(); c.Name = e.ToString(); c.Type = TestBinder.Resolve(e); if (nf >= 0) { c.F = new string[nf]; c.C = new byte[nf]; for (int f = 0; f < nf; f++) { c.F[f] = Str(); c.C[f] = U8(); } } resolve(c); Classes.Add(c); }
        }
        public delegate void Func1(Cls c);
        SrType TypeEnc()
        {
            SrType t = new SrType(); t.Tag = U8();
            if (t.Tag == 0) { t.Name = Str(); return t; }
            if (t.Tag == 3) { t.Inner = TypeEnc(); return t; }
            if ((t.Tag & 0xF0) == 0x20) { t.Inner = TypeEnc(); t.Args = new SrType[(t.Tag & 0xF) + 1]; for (int i = 0; i < t.Args.Length; i++) t.Args[i] = TypeEnc(); return t; }
            throw new Exception("tag " + t.Tag);
        }

        public void ReadAll()
        {
            for (int i = N - 1; i >= 0; i--) try { LoadRec(i, Pre); } catch (Exception) { }
            for (int i = N - 1; i >= 0; i--) try { LoadRec(i, Create); } catch (Exception) { }
        }

        public object LoadRec(int i, int mode)
        {
            object[] t = Tab[i >> 8]; int[] o = Off[i >> 8]; int k = i & 0xFF;
            if (mode != Create && t[k] != null) return t[k];
            if (o[k] < 0) return t[k];
            int save = p; p = o[k];
            if (mode == Ref) mode = Pre;
            if (mode != Pre) o[k] = -1;
            byte code = U8();
            object v = t[k]; Value(code, ref v, mode); t[k] = v;
            p = save; return t[k];
        }

        object RefRead(int mode) { int v = I32(); if (v == 0) return null; return LoadRec(v - 1, mode); }

        public void Value(int code, ref object obj, int mode)
        {
            switch (code)
            {
                case 0: obj = null; return;
                case 2: obj = U8() != 0; return;
                case 3: obj = U8(); return;
                case 5: obj = new DateTime(BitConverter.ToInt64(b, p)); p += 8; return;
                case 7: obj = BitConverter.ToDouble(b, p); p += 8; return;
                case 8: obj = BitConverter.ToInt16(b, p); p += 2; return;
                case 9: obj = I32(); return;
                case 10: obj = BitConverter.ToInt64(b, p); p += 8; return;
                case 11: obj = (sbyte)U8(); return;
                case 12: obj = BitConverter.ToSingle(b, p); p += 4; return;
                case 13: obj = BitConverter.ToUInt16(b, p); p += 2; return;
                case 14: obj = (uint)I32(); return;
                case 15: obj = BitConverter.ToUInt64(b, p); p += 8; return;
                case 1:
                    {
                        int v = I32(); if (v == 0) { obj = null; return; }
                        obj = Tab[(v - 1) >> 8][(v - 1) & 0xFF];
                        if (obj == null && mode != Skip) obj = LoadRec(v - 1, Ref);
                        return;
                    }
                case 16: Inst(Classes[I32()], ref obj, mode); return;
                case 17:
                    {
                        int len = I32(); int ptc; Type et = ElemType(out ptc);
                        if (ptc == 16 || ptc == 17) ptc = 1;
                        if (et == null) { for (int i = 0; i < len; i++) { object x = null; Value(ptc, ref x, Skip); } return; }
                        Array a = obj as Array;
                        if (a == null || a.GetType().GetElementType() != et || a.Length != len) a = Array.CreateInstance(et, len);
                        obj = a;
                        if (mode == Pre) return;
                        for (int i = 0; i < len; i++) { object x = null; Value(ptc, ref x, Ref); try { if (x == null || et.IsAssignableFrom(x.GetType())) a.SetValue(x, i); } catch (Exception) { } }
                        return;
                    }
                case 26: { int i = (int)CUint(); obj = i == 0 ? null : Classes[i - 1].Type; return; }
                case 18: obj = Classes[(int)CUint()].Type; return;
                case 22:
                    {
                        int len = (int)CUint(); int s = p;
                        if (mode != Skip && len >= 0) { Inst(Classes[I32()], ref obj, mode); if (p == s + len) return; }
                        p = s + len; return;
                    }
                case 23:
                    {
                        Cls c = Classes[CInt()]; int bc = U8();
                        object v = null; Value(bc, ref v, mode);
                        obj = c.Type == null || mode == Skip ? v : Enum.ToObject(c.Type, v); return;
                    }
                case 24:
                    {   // test method record: declaring type ref, name ref; resolved by name
                        if (obj != null || mode == Skip) return;
                        Type t = (Type)RefRead(Ref); string nm = (string)RefRead(Ref);
                        obj = t == null ? null : t.GetMethod(nm); return;
                    }
                case 25:
                    {
                        if (obj == null) obj = default(Key);
                        if (mode != Pre) { int i = I32(); if (i >= 0 && i < Keys.Length) obj = Keys[i]; }
                        return;
                    }
            }
            throw new Exception("model: code " + code);
        }

        Type ElemType(out int ptc)
        {
            ptc = U8();
            switch (ptc)
            {
                case 16: return Classes[I32()].Type;
                case 17: { int x; Type t = ElemType(out x); return t == null ? null : t.MakeArrayType(); }
                case 23: return Classes[CInt()].Type;
                case 25: return typeof(Key);
                case 18: case 26: return typeof(Type);
                case 2: return typeof(bool); case 3: return typeof(byte); case 5: return typeof(DateTime); case 7: return typeof(double);
                case 8: return typeof(short); case 9: return typeof(int); case 10: return typeof(long); case 11: return typeof(sbyte);
                case 12: return typeof(float); case 13: return typeof(ushort); case 14: return typeof(uint); case 15: return typeof(ulong);
            }
            return null;
        }

        void Inst(Cls c, ref object obj, int mode)
        {
            Type t = c.Type;
            if (t == typeof(string)) { if (mode == Pre) obj = Str(); else if (obj == null) obj = Str(); return; }
            if (t != null && t.IsGenericType && (t.GetGenericTypeDefinition() == typeof(List<>) || t.GetGenericTypeDefinition() == typeof(Queue<>) || t.GetGenericTypeDefinition() == typeof(Stack<>)) || t == typeof(ArrayList))
            {
                if (mode == Pre) { obj = Activator.CreateInstance(t); return; }
                if (obj == null) return;
                object src = RefRead(Ref);
                if (src == null) return;
                Array a = (Array)src;
                Type et = t == typeof(ArrayList) ? typeof(object) : t.GetGenericArguments()[0];
                if (!et.MakeArrayType().IsInstanceOfType(src)) throw new InvalidCastException();
                if (t == typeof(ArrayList)) ((ArrayList)obj).AddRange(a);
                else if (t.GetGenericTypeDefinition() == typeof(List<>)) foreach (object x in a) ((IList)obj).Add(x);
                else if (t.GetGenericTypeDefinition() == typeof(Queue<>)) foreach (object x in a) t.GetMethod("Enqueue").Invoke(obj, new object[] { x });
                else for (int i = a.Length - 1; i >= 0; i--) t.GetMethod("Push").Invoke(obj, new object[] { a.GetValue(i) });
                return;
            }
            if (t != null && t.IsGenericType && (t.GetGenericTypeDefinition() == typeof(Dictionary<,>) || t.GetGenericTypeDefinition() == typeof(SortedList<,>)))
            {
                if (mode == Pre) { obj = Activator.CreateInstance(t); return; }
                if (obj == null) return;
                int n = (int)CUint(); Type[] g = t.GetGenericArguments();
                for (int i = 0; i < n; i++)
                {
                    object k = null, v = null;
                    Value(StaticCode(g[0]), ref k, Create); Value(StaticCode(g[1]), ref v, Create);
                    if (k != null && v != null) ((IDictionary)obj).Add(k, v);
                }
                return;
            }
            if (t == typeof(Hashtable))
            {
                if (mode == Pre) { obj = new Hashtable(); return; }
                if (obj == null) return;
                int n = (int)CUint();
                for (int i = 0; i < n; i++) { object k = RefRead(Create), v = RefRead(Ref); if (k != null) ((Hashtable)obj).Add(k, v); }
                return;
            }
            if (t == typeof(Blob))
            {   // fix-up class format: string, then a reference
                if (mode == Pre) { obj = new Blob(); return; }
                if (obj == null) return;
                ((Blob)obj).Text = Str(); ((Blob)obj).Ref = RefRead(Ref); return;
            }
            if (t != null && typeof(Delegate).IsAssignableFrom(t))
            {   // test delegate format: target reference, method name
                if (mode == Pre) return;
                object target = RefRead(Ref); string name = Str();
                if (target != null) obj = Delegate.CreateDelegate(t, target, name);
                return;
            }
            if (obj == null && t != null)
            {
                try { obj = t.IsValueType ? Array.CreateInstance(t, 1).GetValue(0) : t.GetConstructor(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic, null, Type.EmptyTypes, null).Invoke(null); }
                catch (Exception) { }
            }
            if (mode == Pre) return;
            if (c.F == null) throw new NullReferenceException();
            for (int f = 0; f < c.F.Length; f++)
            {
                FieldInfo fi = c.Fi == null ? null : c.Fi[f];
                if (obj == null || fi == null) { object x = null; Value(c.C[f], ref x, Skip); continue; }
                object cur = fi.GetValue(obj);
                try
                {
                    Value(c.C[f], ref cur, Ref);
                    if (cur == null) { fi.SetValue(obj, null); continue; }
                    Type un = Nullable.GetUnderlyingType(fi.FieldType) ?? fi.FieldType;
                    if (un.IsAssignableFrom(cur.GetType())) fi.SetValue(obj, cur);
                    else if (un.IsEnum && cur is IConvertible && !(cur is bool) && !(cur is float) && !(cur is double) && !(cur is char)) fi.SetValue(obj, Enum.ToObject(un, cur));
                }
                catch (Exception) { }
            }
        }

        public static byte StaticCode(Type t)
        {
            if (t.IsEnum) return 23;
            switch (Type.GetTypeCode(t))
            {
                case TypeCode.Boolean: return 2; case TypeCode.Byte: return 3; case TypeCode.Char: return 4; case TypeCode.DateTime: return 5;
                case TypeCode.Decimal: return 6; case TypeCode.Double: return 7; case TypeCode.Int16: return 8; case TypeCode.Int32: return 9;
                case TypeCode.Int64: return 10; case TypeCode.SByte: return 11; case TypeCode.Single: return 12; case TypeCode.UInt16: return 13;
                case TypeCode.UInt32: return 14; case TypeCode.UInt64: return 15; case TypeCode.String: return 1;
            }
            if (t == typeof(Key)) return 25;
            if (typeof(Type).IsAssignableFrom(t)) return 26;
            if (typeof(MethodInfo).IsAssignableFrom(t)) return 24;
            return 1;
        }
    }

    // ---- binder for the test: game rules mirrored on test types; Structural = no types (recorded streams) ----
    public sealed class TestBinder : ISrBinder
    {
        public RefModel Engine; public bool Structural; public readonly Dictionary<string, bool> LearnedFix = new Dictionary<string, bool>();
        object[] keys;
        static Type Find(string name)
        {
            Type t = Type.GetType(name) ?? typeof(TestBinder).Assembly.GetType(name) ?? typeof(Queue<>).Assembly.GetType(name);
            return t;
        }
        public static Type Resolve(SrType e)
        {
            if (e.Tag == 0) return Find(e.Name);
            if (e.Tag == 3) { Type t = Resolve(e.Inner); return t == null ? null : t.MakeArrayType(); }
            if ((e.Tag & 0xF0) == 0x20)
            {
                Type d = Resolve(e.Inner); if (d == null) return null;
                Type[] a = new Type[e.Args.Length];
                for (int i = 0; i < a.Length; i++) { a[i] = Resolve(e.Args[i]); if (a[i] == null) return null; }
                return d.MakeGenericType(a);
            }
            return null;
        }
        public Type KeyType { get { return typeof(Key); } }
        public void Keys(uint[] t, uint[] g, ulong[] i) { keys = new object[t.Length]; for (int k = 0; k < t.Length; k++) { Key x; x.T = t[k]; x.G = g[k]; x.I = i[k]; keys[k] = x; } }
        public object Key(int i) { return keys[i]; }
        public object DefaultKey() { return default(Key); }

        public void Bind(SrClass c, int index, int version)
        {
            if (Structural) { BindByName(c); return; }
            Type t = Resolve(c.Enc); c.Type = t; c.Persistable = t != null;
            if (t == null) { c.Kind = SrClass.KNull; return; }
            if (t == typeof(string)) { c.Kind = SrClass.KString; return; }
            if (t == typeof(ArrayList)) { c.Kind = SrClass.KArrayList; c.ElemArray = typeof(object[]); return; }
            if (t == typeof(Hashtable) || t == typeof(Blob) || typeof(Delegate).IsAssignableFrom(t)) { c.Kind = SrClass.KFix; c.FixWhy = "test fix-up"; return; }
            if (t.IsGenericType)
            {
                Type d = t.GetGenericTypeDefinition(); Type[] g = t.GetGenericArguments();
                if (d == typeof(List<>) || d == typeof(Queue<>) || d == typeof(Stack<>))
                {
                    c.Kind = d == typeof(List<>) ? SrClass.KList : d == typeof(Queue<>) ? SrClass.KQueue : SrClass.KStack;
                    c.ElemArray = g[0].MakeArrayType(); c.Adder = d == typeof(Queue<>) ? t.GetMethod("Enqueue") : d == typeof(Stack<>) ? t.GetMethod("Push") : null; return;
                }
                if (d == typeof(Dictionary<,>) || d == typeof(SortedList<,>)) { c.Kind = SrClass.KDict; c.KeyCode = RefModel.StaticCode(g[0]); c.ValCode = RefModel.StaticCode(g[1]); return; }
            }
            c.Kind = t.IsValueType && !t.IsEnum ? SrClass.KValue : t.IsEnum ? SrClass.KNull : SrClass.KPlain;
            if (t.IsEnum) c.Persistable = false;
            c.Ctor = t.IsValueType ? null : t.GetConstructor(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic, null, Type.EmptyTypes, null);
            if (c.FieldNames == null) return;
            c.Fi = new FieldInfo[c.FieldNames.Length]; c.Unnull = new Type[c.Fi.Length];
            for (int f = 0; f < c.Fi.Length; f++)
            {
                FieldInfo fi = t.GetField(c.FieldNames[f], BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                if (fi != null && FieldCode(fi.FieldType) == c.FieldCodes[f]) { c.Fi[f] = fi; c.Unnull[f] = Nullable.GetUnderlyingType(fi.FieldType) ?? fi.FieldType; }
            }
        }
        public static byte FieldCode(Type ft)
        {
            if (Nullable.GetUnderlyingType(ft) != null || ft.IsArray) return 1;
            byte c = RefModel.StaticCode(ft);
            if (c == 1 && ft.IsValueType && !ft.IsEnum) return 16;
            return c;
        }

        // recorded streams: names only (census rules); unknown formatter bodies are learned by retries
        void BindByName(SrClass c)
        {
            string n = c.Enc.Tag == 0 ? c.Enc.Name : (c.Enc.Tag & 0xF0) == 0x20 && c.Enc.Inner.Tag == 0 ? c.Enc.Inner.Name : null;
            c.Persistable = false;
            if (n == "System.String") { c.Kind = SrClass.KString; return; }
            if (n == "System.Collections.Generic.List`1") { c.Kind = SrClass.KList; return; }
            if (n == "System.Collections.Generic.Queue`1") { c.Kind = SrClass.KQueue; return; }
            if (n == "System.Collections.Generic.Stack`1") { c.Kind = SrClass.KStack; return; }
            if (n == "System.Collections.ArrayList") { c.Kind = SrClass.KArrayList; return; }
            if (n == "System.Collections.Generic.Dictionary`2" || n == "System.Collections.Generic.SortedList`2")
            {
                int k = NameCode(c.Enc.Args[0]), v = NameCode(c.Enc.Args[1]);
                if (k < 0 || v < 0) { c.Kind = SrClass.KFix; c.FixWhy = "dictionary of a class or an enum (offline: ambiguous)"; return; }
                c.Kind = SrClass.KDict; c.KeyCode = (byte)k; c.ValCode = (byte)v; return;
            }
            if (n == "System.Collections.Hashtable" || LearnedFix.ContainsKey(c.Name)) { c.Kind = SrClass.KFix; c.FixWhy = "formatter body"; return; }
            c.Kind = SrClass.KPlain;
        }
        static int NameCode(SrType e)
        {
            if (e.Tag == 3 || (e.Tag & 0xF0) == 0x20) return 1;
            switch (e.Name)
            {
                case "System.Boolean": return 2; case "System.Byte": return 3; case "System.Double": return 7; case "System.Int16": return 8;
                case "System.Int32": return 9; case "System.Int64": return 10; case "System.SByte": return 11; case "System.Single": return 12;
                case "System.UInt16": return 13; case "System.UInt32": return 14; case "System.UInt64": return 15; case "System.String": return 1;
                case "System.Object": return 1; case "Sims3.SimIFace.ResourceKey": return 25; case "System.Type": return 26;
            }
            return -1;
        }

        public void FixPrecreate(int r) { Engine.LoadRec(r, RefModel.Pre); }
        public void FixCreate(int r) { Engine.LoadRec(r, RefModel.Create); }
        public object FixResolve(int j) { object o = Engine.Tab[j >> 8][j & 0xFF]; return o != null || Engine.Off[j >> 8][j & 0xFF] < 0 ? o : Engine.LoadRec(j, RefModel.Ref); }
    }

    // ---- synthetic stream writer (the format of docs/035 §2) ----
    public sealed class Writer
    {
        readonly MemoryStream cls = new MemoryStream(); readonly BinaryWriter cw;
        readonly List<byte[]> recs = new List<byte[]>(); readonly List<Key> keys = new List<Key>();
        public int ClassCount;
        public Writer() { cw = new BinaryWriter(cls, Encoding.UTF8); }
        public static void CInt(BinaryWriter w, int v)
        {   // signed compressed integer, as EA's writer (docs/035 §2.2)
            if ((uint)(v + 64) >= 128u) { if ((uint)(v + 8192) >= 16384u) { if ((uint)(v + 1048576) >= 2097152u) { if ((uint)(v + 134217728) >= 268435456u) w.Write((byte)((v >> 28) | 0x80)); w.Write((byte)((v >> 21) | 0x80)); } w.Write((byte)((v >> 14) | 0x80)); } w.Write((byte)((v >> 7) | 0x80)); }
            w.Write((byte)(v & 0x7F));
        }
        public static void CUint(BinaryWriter w, uint v)
        {
            if (v >= 128) { if (v >= 16384) { if (v >= 2097152) { if (v >= 268435456) w.Write((byte)((v >> 28) | 0x80)); w.Write((byte)((v >> 21) | 0x80)); } w.Write((byte)((v >> 14) | 0x80)); } w.Write((byte)((v >> 7) | 0x80)); }
            w.Write((byte)(v & 0x7F));
        }
        void Enc(Type t)
        {
            if (t.IsArray) { cw.Write((byte)3); Enc(t.GetElementType()); return; }
            if (t.IsGenericType && !t.IsGenericTypeDefinition) { Type[] a = t.GetGenericArguments(); cw.Write((byte)(0x20 + a.Length - 1)); Enc(t.GetGenericTypeDefinition()); foreach (Type x in a) Enc(x); return; }
            cw.Write((byte)0); cw.Write(t.FullName);
        }
        public int Class(Type t, params object[] fields) // name, code pairs
        {
            Enc(t);
            CInt(cw, fields.Length / 2);
            for (int i = 0; i < fields.Length; i += 2) { cw.Write((string)fields[i]); cw.Write((byte)(int)fields[i + 1]); }
            return ClassCount++;
        }
        public int ClassNoFields(Type t) { Enc(t); CInt(cw, 0); return ClassCount++; }
        public int Key(uint t, uint g, ulong i) { Key k; k.T = t; k.G = g; k.I = i; keys.Add(k); return keys.Count - 1; }
        public int Reserve() { recs.Add(null); return recs.Count; } // 1-based reference
        public void Set(int refId, Action1 body) { MemoryStream m = new MemoryStream(); BinaryWriter w = new BinaryWriter(m, Encoding.UTF8); body(w); w.Flush(); recs[refId - 1] = m.ToArray(); }
        public delegate void Action1(BinaryWriter w);
        public byte[] Build()
        {
            MemoryStream o = new MemoryStream(); BinaryWriter w = new BinaryWriter(o);
            for (int i = 0; i < 7; i++) w.Write(0);
            int[] offs = new int[recs.Count];
            for (int i = 0; i < recs.Count; i++) { offs[i] = (int)o.Position; w.Write(recs[i]); }
            int offTab = (int)o.Position; foreach (int x in offs) w.Write(x);
            cw.Flush(); int clsTab = (int)o.Position; w.Write(cls.ToArray());
            int keyTab = (int)o.Position; w.Write(keys.Count); foreach (Key k in keys) { w.Write(k.T); w.Write(k.G); w.Write(k.I); }
            w.Flush(); byte[] a = o.ToArray();
            int[] h = { 1280, 1397375567, ClassCount, recs.Count, clsTab, offTab, keyTab };
            for (int i = 0; i < 7; i++) BitConverter.GetBytes(h[i]).CopyTo(a, 4 * i);
            return a;
        }
    }

    public static class Program
    {
        static int fails, checks;
        static void Check(bool ok, string what) { checks++; if (!ok) { fails++; Console.WriteLine("FAIL " + what); } }
        static long Micros() { return Stopwatch.GetTimestamp() * 1000000L / Stopwatch.Frequency; }

        public static int Main(string[] args)
        {
            if (args.Length > 0 && args[0] == "real") { for (int i = 1; i < args.Length; i++) Real(args[i]); }
            else { Synthetic(); Census(); }
            Console.WriteLine((fails == 0 ? "PASS" : "FAIL") + " " + checks + " checks, " + fails + " failed");
            return fails == 0 ? 0 : 1;
        }

        static string W(Type t) { return SrCtorCensus.Why(t, t.IsValueType ? null : t.GetConstructor(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic, null, Type.EmptyTypes, null)); }
        static void Census()
        {
            SrCtorCensus.SetLevel(1, false);   // the game default
            Check(W(typeof(COk)) == null, "census: base chain, collections, string, own method = safe");
            Check(W(typeof(CCctor)) == null, "census: type initializer setting its own static = safe");
            Check(SrCtorCensus.Why(typeof(Vec), null) == null, "census: value type without type initializer = safe");
            Check(W(typeof(CStatic)) == "constructor", "census: static store = unsafe");
            Check(W(typeof(Plain)) == "constructor", "census: counter in a constructor = unsafe");
            Check(W(typeof(CDelegate)) == "constructor", "census: delegate = unsafe");
            Check(W(typeof(COutside)) == "constructor", "census: call outside the chain = unsafe");
            Check(W(typeof(CVirtual)) == "constructor", "census: virtual call = unsafe");
            string w = W(typeof(CCctorBad));
            Check(w != null && w.StartsWith("type initializer"), "census: type initializer calling outside = unsafe (" + w + ")");
            string d = SrCtorCensus.Detail(typeof(CStatic));
            Check(d != null && d.StartsWith("static store ") && d.Contains("CStatic.N"), "census detail names the static store (" + d + ")");
            d = SrCtorCensus.Detail(typeof(CDelegate));
            Check(d != null && d.StartsWith("delegate in "), "census detail names the delegate (" + d + ")");
            d = SrCtorCensus.Detail(typeof(CVirtual));
            Check(d != null && d.StartsWith("virtual call ") && d.EndsWith(".Go"), "census detail names the virtual call (" + d + ")");
            Check(SrCtorCensus.Detail(typeof(COk)) == null, "census detail of a safe class is null");
            // strict statics (level 1 on): reading a static runs that class's type initializer
            Check(W(typeof(CReadsBad)) == "constructor", "census L1: foreign static read with a bad type initializer = unsafe");
            d = SrCtorCensus.Detail(typeof(CReadsBad));
            Check(d != null && d.StartsWith("type initializer of ") && d.Contains("CBadHolder"), "census L1 detail names the type initializer (" + d + ")");
            Check(W(typeof(CTypeof)) != null && W(typeof(CQueue)) != null && W(typeof(CDeep)) != null && W(typeof(CGen<int>)) != null, "census L1: typeof, Queue, depth 7, generic token = unsafe");
            d = SrCtorCensus.Detail(typeof(CDeep));
            Check(d != null && d.StartsWith("call depth over 6"), "census L1 detail: call depth (" + d + ")");
            // level 2
            SrCtorCensus.SetLevel(2, false);
            Check(W(typeof(CTypeof)) == null && W(typeof(CQueue)) == null, "census L2: typeof and System.dll Queue = safe");
            Check(W(typeof(CDelegate)) != null && W(typeof(CCctorBad)) != null, "census L2: delegate and bad type initializer stay unsafe");
            // level 3
            SrCtorCensus.SetLevel(3, false);
            Check(W(typeof(CDelegate)) == null, "census L3: own delegate in own field = safe");
            Check(W(typeof(CDelegateOut)) != null, "census L3: delegate to a method outside the chain = unsafe");
            Check(W(typeof(CVirtual)) != null && W(typeof(CDeep)) != null, "census L3: virtual call and depth 7 stay unsafe");
            // level 4
            SrCtorCensus.SetLevel(4, false);
            Check(W(typeof(CVirtual)) == null, "census L4: virtual call on this resolved to the own (empty) override = safe");
            Check(W(typeof(CVirtualBad)) == "constructor", "census L4: the own override storing a static = unsafe (memo per class)");
            Check(W(typeof(CVLocal)) == "constructor", "census L4: virtual call on a local = unsafe (" + SrCtorCensus.Detail(typeof(CVLocal)) + ")");
            Check(W(typeof(CDeep)) == null, "census L4: depth 7 within 8 = safe");
            Check(W(typeof(CGen<int>)) != null, "census L4: unlisted generic token = unsafe");
            string[] keep = (string[])SrCtorCensus.Reviewed.Clone();
            SrCtorCensus.Reviewed[0] = typeof(CGen<>).FullName; SrCtorCensus.SetLevel(4, false);
            Check(W(typeof(CGen<int>)) == null, "census L4: reviewed generic constructor = safe");
            SrCtorCensus.SetLevel(3, false);
            Check(W(typeof(CGen<int>)) != null, "census L3: reviewed list not used below level 4");
            keep.CopyTo(SrCtorCensus.Reviewed, 0);
            SrCtorCensus.SetLevel(1, false); SrCtorCensus.GenericContext = true;
            Check(SrCtorCensus.CheckCtor(typeof(CGen<int>).GetConstructor(Type.EmptyTypes)) == null, "census: generic-context resolve proves the generic constructor (offline self-check path)");
            SrCtorCensus.GenericContext = false;
            // level 5: only a type initializer reported as run is skipped; unknown counts as not run
            SrCtorCensus.SetLevel(4, false); SrCtorCensus.Inited = delegate(Type t) { return 1; };
            Check(W(typeof(CCctorBad)) != null, "census L4: Inited is not consulted");
            SrCtorCensus.SetLevel(5, false);
            Check(W(typeof(CCctorBad)) == null && W(typeof(CReadsBad)) == null && SrCtorCensus.InitYes >= 2, "census L5: type initializers that ran = skipped (" + SrCtorCensus.InitYes + ")");
            SrCtorCensus.SetLevel(5, false); SrCtorCensus.Inited = delegate(Type t) { return -1; };
            Check(W(typeof(CCctorBad)) != null && SrCtorCensus.InitUnknown >= 1, "census L5: unknown = not run = unsafe");
            SrCtorCensus.SetLevel(5, false); SrCtorCensus.Inited = delegate(Type t) { throw new InvalidOperationException(); };
            Check(W(typeof(CCctorBad)) != null, "census L5: a throwing check = not run");
            SrCtorCensus.SetLevel(5, false); SrCtorCensus.Inited = null;
            Check(W(typeof(CCctorBad)) != null, "census L5: no native check = not run");
            Check(W(typeof(CStatic)) == "constructor", "census L5: a static store in the constructor stays unsafe");
            // offline-only pure callees
            SrCtorCensus.SetLevel(1, false);
            Check(W(typeof(CPure)) == "constructor", "census L1: pure outside helper = unsafe");
            SrCtorCensus.SetLevel(1, true);
            Check(W(typeof(CPure)) == null && W(typeof(COutside)) == "constructor", "census pure callees: pure helper safe, Console call unsafe");
            SrCtorCensus.SetLevel(1, false);
        }

        // ---- synthetic streams ----
        static byte[] Rich(bool withFix, bool unknown, int badCode)
        {
            Writer w = new Writer();
            int cPlain = w.Class(typeof(Plain),
                "A", 9, "B", 10, "C", 2, "D", 7, "S", 1, "Next", 1, "Arr", 1, "L", 1, "Dict", 1, "E", 23, "E2", 23, "V", 16, "NV", 1, "Box", 1,
                "Ty", 26, "K", 25, "Callback", 1, "Bl", 1, "Q", 1, "St", 1, "AL", 1, "H", 1, "Kids", 1, "LP", 1, "DP", 1, "When", 5, "Keys", 1,
                "Dropped", 10, "Gone", 9);
            int cStr = w.ClassNoFields(typeof(string)), cVec = w.Class(typeof(Vec), "X", 12, "Y", 12), cColor = w.ClassNoFields(typeof(Color)), cSmall = w.ClassNoFields(typeof(Small));
            int cListI = w.ClassNoFields(typeof(List<int>)), cListP = w.ClassNoFields(typeof(List<Plain>)), cDict = w.ClassNoFields(typeof(Dictionary<string, int>)), cDictP = w.ClassNoFields(typeof(Dictionary<int, Plain>));
            int cQ = w.ClassNoFields(typeof(Queue<string>)), cSt = w.ClassNoFields(typeof(Stack<int>)), cAL = w.ClassNoFields(typeof(ArrayList)), cH = w.ClassNoFields(typeof(Hashtable));
            int cCb = w.ClassNoFields(typeof(Cb)), cBlob = w.ClassNoFields(typeof(Blob)), cThrows = w.Class(typeof(Throws), "A", unknown ? badCode : 9), cObj = w.ClassNoFields(typeof(object)), cFlaky = w.Class(typeof(Flaky), "A", 9);
            int k0 = w.Key(0x1, 0x2, 0x300000004UL); w.Key(5, 6, 7);
            int root = w.Reserve(), second = w.Reserve(), s1 = w.Reserve(), s2 = w.Reserve(), arr = w.Reserve(), listI = w.Reserve(), arrI = w.Reserve(),
                dict = w.Reserve(), vecBox = w.Reserve(), q = w.Reserve(), qa = w.Reserve(), stk = w.Reserve(), sta = w.Reserve(), al = w.Reserve(), ala = w.Reserve(),
                kids = w.Reserve(), lp = w.Reserve(), lpa = w.Reserve(), dp = w.Reserve(), keysArr = w.Reserve(), thr = w.Reserve(), boxedInt = w.Reserve(), enumRec = w.Reserve(),
                kidsLow = w.Reserve(), flaky = w.Reserve();
            w.Set(flaky, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cFlaky); b.Write(5); });
            int cb = 0, blob = 0, ht = 0, s3 = 0;
            if (withFix) { cb = w.Reserve(); blob = w.Reserve(); ht = w.Reserve(); s3 = w.Reserve(); }
            Action2 plain = delegate(BinaryWriter b, int a, int next, bool full)
            {
                b.Write((byte)16); b.Write(cPlain);
                b.Write(a); b.Write(123456789012L); b.Write((byte)1); b.Write(2.5); b.Write(s1); b.Write(next); b.Write(full ? arrI : 0);
                b.Write(full ? listI : 0); b.Write(full ? dict : 0);
                Writer.CInt(b, cColor); b.Write((byte)9); b.Write(7);
                Writer.CInt(b, cSmall); b.Write((byte)3); b.Write((byte)200);
                b.Write(cVec); b.Write(1.5f); b.Write(-2f);
                b.Write(full ? vecBox : 0); b.Write(full ? boxedInt : 0);
                Writer.CUint(b, (uint)cPlain + 1);
                b.Write(k0);
                b.Write(withFix && full ? cb : 0); b.Write(withFix && full ? blob : 0);
                b.Write(full ? q : 0); b.Write(full ? stk : 0); b.Write(full ? al : 0); b.Write(withFix && full ? ht : 0);
                b.Write(full ? kids : (a == 2 ? kidsLow : 0)); b.Write(full ? lp : 0); b.Write(full ? dp : 0); b.Write(637000000000000000L); b.Write(full ? keysArr : 0);
                b.Write(99L); b.Write(5);
            };
            w.Set(root, delegate(BinaryWriter b) { plain(b, 1, second, true); });
            w.Set(second, delegate(BinaryWriter b) { plain(b, 2, root, false); });
            w.Set(s1, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cStr); b.Write("héllo"); });
            w.Set(s2, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cStr); b.Write("key"); });
            w.Set(arr, delegate(BinaryWriter b) { b.Write((byte)17); b.Write(2); b.Write((byte)16); b.Write(cPlain); b.Write(root); b.Write(second); });
            w.Set(listI, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cListI); b.Write(arrI); });
            w.Set(arrI, delegate(BinaryWriter b) { b.Write((byte)17); b.Write(3); b.Write((byte)9); b.Write(4); b.Write(5); b.Write(6); });
            w.Set(dict, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cDict); Writer.CUint(b, 2); b.Write(s2); b.Write(10); b.Write(s1); b.Write(11); });
            w.Set(vecBox, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cVec); b.Write(3f); b.Write(4f); });
            w.Set(q, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cQ); b.Write(qa); });
            w.Set(qa, delegate(BinaryWriter b) { b.Write((byte)17); b.Write(2); b.Write((byte)16); b.Write(cStr); b.Write(s1); b.Write(s2); });
            w.Set(stk, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cSt); b.Write(sta); });
            w.Set(sta, delegate(BinaryWriter b) { b.Write((byte)17); b.Write(3); b.Write((byte)9); b.Write(1); b.Write(2); b.Write(3); });
            w.Set(al, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cAL); b.Write(ala); });
            w.Set(ala, delegate(BinaryWriter b) { b.Write((byte)17); b.Write(withFix ? 3 : 2); b.Write((byte)16); b.Write(cObj); b.Write(s1); b.Write(root); if (withFix) b.Write(blob); });
            w.Set(kids, delegate(BinaryWriter b) { b.Write((byte)17); b.Write(withFix ? 3 : 2); b.Write((byte)16); b.Write(cPlain); b.Write(second); b.Write(0); if (withFix) b.Write(blob); });
            w.Set(lp, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cListP); b.Write(lpa); });
            w.Set(lpa, delegate(BinaryWriter b) { b.Write((byte)17); b.Write(2); b.Write((byte)16); b.Write(cPlain); b.Write(root); b.Write(second); });
            w.Set(dp, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cDictP); Writer.CUint(b, withFix ? 3u : 2u); b.Write(1); b.Write(root); b.Write(2); b.Write(second); if (withFix) { b.Write(3); b.Write(blob); } });
            w.Set(keysArr, delegate(BinaryWriter b) { b.Write((byte)17); b.Write(3); b.Write((byte)25); b.Write(0); b.Write(1); b.Write(9); });
            w.Set(thr, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cThrows); b.Write(3); });
            w.Set(boxedInt, delegate(BinaryWriter b) { b.Write((byte)9); b.Write(42); });
            w.Set(enumRec, delegate(BinaryWriter b) { b.Write((byte)23); Writer.CInt(b, cColor); b.Write((byte)9); b.Write(2); });
            w.Set(kidsLow, delegate(BinaryWriter b) { b.Write((byte)17); b.Write(1); b.Write((byte)16); b.Write(cPlain); b.Write(withFix ? blob : root); });
            if (withFix)
            {
                w.Set(cb, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cCb); b.Write(second); b.Write("Hit"); });
                w.Set(blob, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cBlob); b.Write("blob text"); b.Write(root); });
                w.Set(ht, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cH); Writer.CUint(b, 1); b.Write(s3); b.Write(root); });
                w.Set(s3, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cStr); b.Write("ht key"); });
            }
            return w.Build();
        }
        delegate void Action2(BinaryWriter b, int a, int next, bool full);

        static RefModel Model(byte[] s)
        {
            Flaky.Calls = 0;
            RefModel m = new RefModel(s);
            m.Load(delegate(RefModel.Cls c)
            {
                if (c.Type != null && c.F != null)
                {
                    c.Fi = new FieldInfo[c.F.Length];
                    for (int f = 0; f < c.F.Length; f++) { FieldInfo fi = c.Type.GetField(c.F[f], BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic); if (fi != null && TestBinder.FieldCode(fi.FieldType) == c.C[f]) c.Fi[f] = fi; }
                }
            });
            return m;
        }

        // our reader, k units per step; for fix-ups the binder's engine is a model sharing our tables
        static ScriptStreamReader Ours(byte[] s, int k, out TestBinder bind)
        {
            bind = new TestBinder(); Flaky.Calls = 0;
            ScriptStreamReader r = new ScriptStreamReader(s, bind, Micros);
            int guard = 0;
            while (r.Step(k, long.MaxValue)) if (++guard > 10000000) throw new Exception("no progress");
            if (r.Stage == ScriptStreamReader.SReady)
            {
                RefModel e = Model(s); e.Tab = r.Tables; e.Off = r.Offsets; bind.Engine = e;
                r.Finish();
            }
            return r;
        }

        static void Synthetic()
        {
            Console.WriteLine("synthetic streams (written from the format, not recorded)");
            foreach (bool fix in new bool[] { false, true })
            {
                byte[] s = Rich(fix, false, 0);
                RefModel m = Model(s); int b0 = Plain.Built; m.ReadAll(); int built = Plain.Built - b0;
                TestBinder tb; b0 = Plain.Built;
                ScriptStreamReader all = Ours(s, int.MaxValue, out tb);
                Check(all.Stage == ScriptStreamReader.SDone, (fix ? "fix" : "plain") + ": done (stage " + ScriptStreamReader.StageNames[all.Stage] + " " + all.Why + ")");
                if (all.Stage != ScriptStreamReader.SDone) continue;
                Check(Plain.Built - b0 == built, (fix ? "fix" : "plain") + ": constructor calls " + (Plain.Built - b0) + " = model " + built);
                string d = Same(m.Tab, all.Tables, m.N);
                Check(d == null, (fix ? "fix" : "plain") + ": round trip equals the model: " + d);
                Check(fix ? all.FixRecords == 3 && all.Patches > 0 && all.Deferred > 0 : all.FixRecords == 0 && all.Patches == 0, (fix ? "fix" : "plain") + ": fix-ups " + all.FixRecords + ", patches " + all.Patches + ", deferred " + all.Deferred);
                Check(all.Tables[0][24] is Flaky && ((Flaky)all.Tables[0][24]).A == 5, (fix ? "fix" : "plain") + ": a constructor that failed in precreate is retried in create");
                Check(all.Swallowed == 0 && all.Tables[0][20] == null, (fix ? "fix" : "plain") + ": a throwing constructor leaves its record null in both passes, nothing escapes (" + all.Swallowed + " swallowed)");
                // resume at every boundary, and odd slice sizes
                foreach (int k in new int[] { 1, 2, 3, 7 })
                {
                    ScriptStreamReader r = Ours(s, k, out tb);
                    string dk = r.Stage == ScriptStreamReader.SDone ? Same(m.Tab, r.Tables, m.N) : "stage " + r.Stage;
                    Check(dk == null, (fix ? "fix" : "plain") + ": K=" + k + " resumed after every " + k + " units equals the model: " + dk);
                    if (k == 1) Check(r.Steps == r.Units && r.Units == 1 + r.ClassCount + 3 * r.N, "K=1 steps " + r.Steps + " = units " + r.Units + " = header + classes + 3 x records");
                }
                // budget: a zero budget still makes one unit per call
                ScriptStreamReader z = new ScriptStreamReader(s, new TestBinder(), Micros);
                int calls = 0; while (z.Step(1000, 0)) calls++;
                Check(z.Units == calls + 1 && z.Stage == ScriptStreamReader.SReady, "budget 0: one unit per call (" + z.Units + " units, " + (calls + 1) + " calls)");
            }
            // fix-up specifics (against the model, record by record)
            {
                byte[] s = Rich(true, false, 0); TestBinder tb;
                ScriptStreamReader r = Ours(s, 1, out tb);
                Plain root = (Plain)r.Tables[0][0];
                Check(root.Callback != null && root.Callback.Target == r.Tables[0][1], "fix-up: delegate field patched to the delegate EA's engine built, target = record 1");
                Check(root.Bl != null && root.Bl.Text == "blob text" && root.Bl.Ref == root, "fix-up: fix-up class built by the engine, its reference back to an object of ours");
                Check(root.AL != null && root.AL.Count == 3 && root.AL[2] == root.Bl, "fix-up: ArrayList deferred until its array's patched slot (source after it)");
                Check(root.Kids != null && root.Kids.Length == 3 && root.Kids[2] == null && root.Kids[0] == r.Tables[0][1], "fix-up: array slot patch with a class check (Blob is not a Plain: slot stays null as in EA)");
                Check(root.DP != null && root.DP.Count == 2, "fix-up: dictionary with a fix-up value deferred, EA's Add drops the wrong-type entry and stops (" + (root.DP == null ? -1 : root.DP.Count) + ")");
                Check(root.H != null && root.H.Count == 1, "fix-up: hashtable (fix-up class) built by the engine");
                Plain second = (Plain)r.Tables[0][1];
                Check(second.Kids != null && second.Kids.Length == 1 && second.Kids[0] == null, "fix-up: a lower array with a fix-up slot that is no Plain: null, as EA");
            }
            // fallback on unknown records: before any constructor runs
            foreach (int bad in new int[] { 200, 4, 6, 27 })
            {
                byte[] s = Rich(true, true, bad); int b0 = Plain.Built;
                ScriptStreamReader r = new ScriptStreamReader(s, new TestBinder(), Micros);
                while (r.Step(5, long.MaxValue)) { }
                Check(r.Stage == ScriptStreamReader.SFallback && r.WhyRecord >= 0 && Plain.Built == b0, "unknown code " + bad + ": fallback at record " + r.WhyRecord + " (" + r.Why + "), no constructor ran");
            }
            {   // a truncated stream and a broken tag
                byte[] s = Rich(false, false, 0); byte[] t = new byte[s.Length]; s.CopyTo(t, 0); BitConverter.GetBytes(1).CopyTo(t, 4);
                ScriptStreamReader r = new ScriptStreamReader(t, new TestBinder(), Micros); while (r.Step(5, long.MaxValue)) { }
                Check(r.Stage == ScriptStreamReader.SFallback && r.Why == "tag", "bad tag: fallback (" + r.Why + ")");
                byte[] u = new byte[s.Length]; s.CopyTo(u, 0); u[BitConverter.ToInt32(s, 20) - 3] = 0xFF; // last record's last bytes
                r = new ScriptStreamReader(u, new TestBinder(), Micros); while (r.Step(5, long.MaxValue)) { }
                Check(r.Stage != ScriptStreamReader.SFallback || r.WhyRecord >= 0, "damaged last record: " + ScriptStreamReader.StageNames[r.Stage] + " " + r.Why);
            }
            {   // mutation: a reader that skipped the create pass's constructor retry would differ; checked by flipping a field code
                byte[] s = Rich(false, false, 0); TestBinder tb;
                ScriptStreamReader r = Ours(s, int.MaxValue, out tb);
                ((Plain)r.Tables[0][0]).A = 1000;
                RefModel m = Model(s); m.ReadAll();
                Check(Same(m.Tab, r.Tables, m.N) != null, "mutation: the comparer sees one changed field");
            }
        }

        // ---- graph comparison: record i of A against record i of B; references by record index ----
        static string Same(object[][] a, object[][] b, int n)
        {
            Dictionary<object, int> ia = Index(a, n), ib = Index(b, n);
            for (int i = 0; i < n; i++)
            {
                string d = Eq(a[i >> 8][i & 0xFF], b[i >> 8][i & 0xFF], ia, ib, true, 0);
                if (d != null) return "record " + i + ": " + d;
            }
            return null;
        }
        sealed class ByRef : IEqualityComparer<object> { public new bool Equals(object x, object y) { return ReferenceEquals(x, y); } public int GetHashCode(object o) { return System.Runtime.CompilerServices.RuntimeHelpers.GetHashCode(o); } }
        static Dictionary<object, int> Index(object[][] t, int n)
        {
            Dictionary<object, int> d = new Dictionary<object, int>(new ByRef());
            for (int i = 0; i < n; i++) { object o = t[i >> 8][i & 0xFF]; if (o != null && !o.GetType().IsValueType && !(o is string) && !d.ContainsKey(o)) d[o] = i; }
            return d;
        }
        static string Eq(object x, object y, Dictionary<object, int> ia, Dictionary<object, int> ib, bool top, int depth)
        {
            if (x == null || y == null) return x == y ? null : "null vs " + (x ?? y).GetType().Name;
            if (x.GetType() != y.GetType()) return x.GetType().Name + " vs " + y.GetType().Name;
            if (depth > 8) return null;
            Type t = x.GetType();
            if (t.IsPrimitive || t.IsEnum || x is string || x is DateTime || x is Type || x is decimal) return x.Equals(y) ? null : x + " vs " + y;
            if (!top && !t.IsValueType)
            {
                int i, j; bool hx = ia.TryGetValue(x, out i), hy = ib.TryGetValue(y, out j);
                if (hx || hy) return hx && hy && i == j ? null : "reference to record " + (hx ? i : -1) + " vs " + (hy ? j : -1);
            }
            if (x is Delegate) { Delegate p = (Delegate)x, q = (Delegate)y; return p.Method != q.Method ? "delegate method" : Eq(p.Target, q.Target, ia, ib, false, depth + 1); }
            if (x is IEnumerable)
            {
                List<object> lx = new List<object>(), ly = new List<object>();
                foreach (object o in (IEnumerable)x) lx.Add(o); foreach (object o in (IEnumerable)y) ly.Add(o);
                if (lx.Count != ly.Count) return "count " + lx.Count + " vs " + ly.Count;
                for (int k = 0; k < lx.Count; k++) { string d = Eq(lx[k], ly[k], ia, ib, false, depth + 1); if (d != null) return "[" + k + "] " + d; }
                return null;
            }
            for (Type c = t; c != null && c != typeof(object); c = c.BaseType)
                foreach (FieldInfo f in c.GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
                {
                    string d = Eq(f.GetValue(x), f.GetValue(y), ia, ib, false, depth + 1);
                    if (d != null) return f.Name + ": " + d;
                }
            return null;
        }

        // ---- recorded streams: validate stage over every record ----
        static void Real(string file)
        {
            byte[] s = File.ReadAllBytes(file);
            int learned; long t0 = Micros();
            ScriptStreamReader r = ValidateRecorded(s, out learned);
            long ms = (Micros() - t0) / 1000;
            bool ok = r.Stage == ScriptStreamReader.SPrecreate || r.Stage == ScriptStreamReader.SReady;
            int ours = r.N - r.FixRecords;
            Console.WriteLine("real (recorded) " + Path.GetFileName(file) + ": " + r.N + " records, " + r.ClassCount + " classes, validate " + (ok ? "ok" : "FALLBACK record " + r.WhyRecord + ": " + r.Why)
                + ", ours " + ours + " (" + (r.N == 0 ? 0 : 100L * ours / r.N) + "%), fix-up " + r.FixRecords + ", classes learned as formatter bodies " + learned + ", " + ms + " ms");
            Console.WriteLine("  kinds of class records: " + string.Join(", ", Kinds(r)));
            if (ok)
            {   // the largest fix-up groups: by record type code, and by class for class records
                Dictionary<string, int> by = new Dictionary<string, int>();
                int ot = BitConverter.ToInt32(s, 20);
                for (int i = 0; i < r.N; i++)
                {
                    if (r.Status(i) != 2) continue;
                    int at = BitConverter.ToInt32(s, ot + 4 * i); byte code = s[at];
                    string key = code == 16 ? r.Classes[BitConverter.ToInt32(s, at + 1)].Name : code == 20 ? "<group token>" : code == 24 ? "<method>" : "<code " + code + ">";
                    int v; by.TryGetValue(key, out v); by[key] = v + 1;
                }
                List<KeyValuePair<string, int>> l = new List<KeyValuePair<string, int>>(by);
                l.Sort(delegate(KeyValuePair<string, int> x, KeyValuePair<string, int> y) { return y.Value.CompareTo(x.Value); });
                StringBuilder sb = new StringBuilder("  largest fix-up groups:");
                for (int i = 0; i < l.Count && i < 8; i++) sb.Append(' ').Append(l[i].Key).Append(' ').Append(l[i].Value).Append(';');
                Console.WriteLine(sb.ToString());
            }
            Check(ok, "real " + Path.GetFileName(file) + ": every record parses to its exact end or is a fix-up");
        }

        // validate stage of a recorded stream with the structural binder (also used by tools/ctor-census)
        public static ScriptStreamReader ValidateRecorded(byte[] s, out int learned)
        {
            TestBinder tb = new TestBinder(); tb.Structural = true;
            ScriptStreamReader r = null; learned = 0;
            for (int round = 0; round < 400; round++)
            {
                r = new ScriptStreamReader(s, tb, Micros);
                while (r.Stage <= ScriptStreamReader.SValidate && r.Step(4096, long.MaxValue)) { }
                if (r.Stage != ScriptStreamReader.SFallback || r.WhyRecord < 0 || r.WhyRecord >= r.N) break;
                // a class whose body is a formatter's (offline we cannot know): learn it as a fix-up and run again
                int at = BitConverter.ToInt32(s, BitConverter.ToInt32(s, 20) + 4 * r.WhyRecord);
                if (s[at] != 16) break;
                SrClass c = r.Classes[BitConverter.ToInt32(s, at + 1)];
                if (tb.LearnedFix.ContainsKey(c.Name) || c.Kind != SrClass.KPlain) break;
                tb.LearnedFix[c.Name] = true; learned++;
            }
            return r;
        }
        static string[] Kinds(ScriptStreamReader r) { List<string> l = new List<string>(); for (int k = 0; k < r.KindCount.Length; k++) if (r.KindCount[k] > 0) l.Add(SrClass.KindNames[k] + " " + r.KindCount[k]); return l.ToArray(); }
    }
}
