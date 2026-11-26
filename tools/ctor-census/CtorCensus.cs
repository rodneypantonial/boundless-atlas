// Offline constructor census (docs/035 §9): how many records of recorded script streams belong to classes whose
// constructor SrCtorCensus (mods/atlas/src/StreamReader.cs) proves safe to run early at each [PagedLots] CtorRules level
// (SrCtorCensus.SetLevel), why the rest fail, and the offline-only pure-callee rule. Driver: tools/ctor-census.ts. Compiled with
// StreamReader.cs and tools/stream-reader-test/StreamReaderTest.cs (structural validate of recorded streams).
//   ctorcensus.exe self-test
//   ctorcensus.exe [--dll <script dll>]... [--stream <label>=<file.objs>]... [--csv <file>]
// Game DLLs are loaded into this .NET Framework process only to read types and IL: no game method or type initializer
// is invoked.
using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Text;

namespace Atlas.Census
{
    public sealed class Row
    {
        public string Name, Asm, Kind;                 // Kind: census, unresolved, delegate, ipersistable
        public string[] Why = new string[Program.L], Detail = new string[Program.L]; // per ladder level, null = pass
        public long Records; public bool Hook; public int Streams; public Type Type;
        public int FirstPass { get { for (int i = 0; i < Program.L; i++) if (Why[i] == null) return i; return -1; } }
    }

    public sealed class Tally
    {
        public long N, NoCtor, Formatter, FixOther, Census, Unresolved, Delegate, Persistable, Hook;
        public long[] Pass = new long[Program.L];
        public readonly Dictionary<string, Row> Rows = new Dictionary<string, Row>();
    }

    public static class Program
    {
        // the ladder: [PagedLots] CtorRules levels 1..5 (SrCtorCensus.Level), then level 5 plus the offline-only pure callees.
        // Offline, level 5 assumes every type initializer has run (an upper bound: in game the native check decides per class).
        public static readonly int[] Ladder = { 1, 2, 3, 4, 5, 5 };
        public static readonly bool[] Pure = { false, false, false, false, false, true };
        public static readonly string[] Tag = { "R1", "R2", "R3", "R4", "R5", "R5+pure" };
        public static readonly string[] LadderNames = { "R1 CtorRules=1 (default: game rules + strict statics)", "R2 =2 + intrinsics and System collections",
            "R3 =3 + own delegates", "R4 =4 + adapters (reviewed generics, own override, depth 8)", "R5 =5 + type initializers already run (offline: assumed for all)",
            "R5+pure (offline only) + pure callees" };
        public const int L = 6;
        static readonly List<Assembly> sAsms = new List<Assembly>();
        static readonly Dictionary<string, string> sPaths = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        static readonly string[] Hooks = { "OnLoad", "OnPostLoad", "OnLoadFixup", "OnPostLoadFixup", "PostLoad", "OnLoaded" };

        public static int Main(string[] args)
        {
            if (args.Length == 1 && args[0] == "self-test") return SelfTest();
            List<KeyValuePair<string, string>> streams = new List<KeyValuePair<string, string>>();
            string csv = null;
            for (int i = 0; i + 1 < args.Length; i += 2)
            {
                if (args[i] == "--dll") sPaths[Path.GetFileNameWithoutExtension(args[i + 1])] = args[i + 1];
                else if (args[i] == "--stream") { int e = args[i + 1].IndexOf('='); streams.Add(new KeyValuePair<string, string>(args[i + 1].Substring(0, e), args[i + 1].Substring(e + 1))); }
                else if (args[i] == "--csv") csv = args[i + 1];
                else { Console.Error.WriteLine("unknown argument " + args[i]); return 2; }
            }
            AppDomain.CurrentDomain.AssemblyResolve += delegate(object s, ResolveEventArgs e)
            {
                string n = new AssemblyName(e.Name).Name, p;
                return sPaths.TryGetValue(n, out p) ? Assembly.LoadFrom(p) : null;
            };
            int bad = 0;
            foreach (KeyValuePair<string, string> kv in sPaths)
            {
                // EA's own mscorlib / System / System.Xml stay the runtime's: their types unify to the runtime copies
                if (kv.Key == "mscorlib" || kv.Key == "System" || kv.Key == "System.Xml") continue;
                try { sAsms.Add(Assembly.LoadFrom(kv.Value)); } catch (Exception e) { Console.WriteLine("load " + kv.Key + ": " + e.GetType().Name); bad++; }
            }
            for (int i = 0; i < L; i++) Console.WriteLine("ladder " + LadderNames[i]);
            Tally all = new Tally();
            foreach (KeyValuePair<string, string> kv in streams) Console.WriteLine(Line(kv.Key, Stream(File.ReadAllBytes(kv.Value), all)));
            if (streams.Count > 1) Console.WriteLine(Line("all streams", all));
            if (streams.Count > 0) { Tops(all); if (!ReviewedCheck(all)) bad++; }
            Dlls();
            if (csv != null) Csv(all, csv);
            return bad == 0 ? 0 : 1;
        }

        static string Pct(long a, long n) { return n == 0 ? "0.0%" : (100.0 * a / n).ToString("F1") + "%"; }

        public static string Line(string label, Tally t)
        {
            StringBuilder sb = new StringBuilder("stream " + label + ": " + t.N + " records; no constructor " + t.NoCtor + " (" + Pct(t.NoCtor, t.N) + "), formatter classes "
                + t.Formatter + " (" + Pct(t.Formatter, t.N) + "), fix-up offline " + t.FixOther + " (" + Pct(t.FixOther, t.N) + "), delegate " + t.Delegate + ", IPersistable "
                + t.Persistable + ", unresolved " + t.Unresolved + ", load hooks " + t.Hook + "; census classes " + t.Census + " records (" + Pct(t.Census, t.N) + ") pass:");
            for (int i = 0; i < L; i++) sb.Append(" " + Tag[i] + " " + t.Pass[i] + " (" + Pct(t.Pass[i], t.Census) + " of census, " + Pct(t.Pass[i], t.N) + " of all)" + (i + 1 < L ? ";" : ""));
            return sb.ToString();
        }

        // ---- one recorded stream: per record category, per class verdicts on the ladder ----
        public static Tally Stream(byte[] s, Tally all)
        {
            int learned;
            ScriptStreamReader r = T.Program.ValidateRecorded(s, out learned);
            if (r.Stage != ScriptStreamReader.SPrecreate && r.Stage != ScriptStreamReader.SReady) throw new InvalidDataException("validate failed: " + r.Why);
            Tally t = new Tally();
            int ot = BitConverter.ToInt32(s, 20);
            long[] perClass = new long[r.ClassCount];
            for (int i = 0; i < r.N; i++)
            {
                t.N++;
                int at = BitConverter.ToInt32(s, ot + 4 * i);
                if (r.Status(i) == 2) { t.FixOther++; continue; }      // fix-up already (delegates, formatter bodies, group tokens...)
                if (s[at] != 16) { t.NoCtor++; continue; }              // arrays, boxed values, enums, types: no constructor runs
                perClass[BitConverter.ToInt32(s, at + 1)]++;
            }
            for (int ci = 0; ci < r.ClassCount; ci++)
            {
                if (perClass[ci] == 0) continue;
                SrClass c = r.Classes[ci]; long n = perClass[ci];
                if (c.Kind != SrClass.KPlain && c.Kind != SrClass.KValue) { t.Formatter += n; continue; } // string and collections: EA's formatter, no census
                Row v = Verdict(c.Enc, c.Name);
                Row row; if (!t.Rows.TryGetValue(v.Name, out row)) t.Rows[v.Name] = row = Copy(v);
                row.Records += n;
                Row a; if (!all.Rows.TryGetValue(v.Name, out a)) { all.Rows[v.Name] = a = Copy(v); }
                if (row.Records == n) a.Streams++;
                a.Records += n;
                Count(t, v, n); Count(all, v, n);
            }
            all.N += t.N; all.NoCtor += t.NoCtor; all.FixOther += t.FixOther; all.Formatter += t.Formatter;
            return t;
        }
        static Row Copy(Row r) { Row a = new Row(); a.Name = r.Name; a.Asm = r.Asm; a.Kind = r.Kind; a.Why = r.Why; a.Detail = r.Detail; a.Hook = r.Hook; a.Type = r.Type; return a; }

        static void Count(Tally t, Row row, long n)
        {
            switch (row.Kind)
            {
                case "unresolved": t.Unresolved += n; return;
                case "delegate": t.Delegate += n; return;
                case "ipersistable": t.Persistable += n; return;
            }
            t.Census += n;
            for (int i = 0; i < L; i++) if (row.Why[i] == null) t.Pass[i] += n;
            if (row.Hook) t.Hook += n;
        }

        static readonly Dictionary<string, Row> sVerdicts = new Dictionary<string, Row>();
        static Row Verdict(SrType enc, string name)
        {
            Row v;
            if (sVerdicts.TryGetValue(name, out v)) return v;
            v = new Row(); v.Name = name;
            Type t = Resolve(enc); v.Type = t;
            if (t == null) v.Kind = "unresolved";
            else
            {
                v.Asm = t.Assembly.GetName().Name;
                if (typeof(Delegate).IsAssignableFrom(t)) v.Kind = "delegate";
                else if (Persistable(t)) v.Kind = "ipersistable";
                else
                {
                    v.Kind = "census";
                    ConstructorInfo ctor = t.IsValueType ? null : t.GetConstructor(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic, null, Type.EmptyTypes, null);
                    for (int i = 0; i < L; i++) v.Why[i] = Run(t, ctor, i, out v.Detail[i]);
                    v.Hook = HasHook(t);
                }
            }
            if (v.Kind != "census") for (int i = 0; i < L; i++) v.Why[i] = v.Kind;
            sVerdicts[name] = v;
            return v;
        }

        // one census verdict at ladder step i (the memo is per level: SetLevel resets it)
        public static string Run(Type t, ConstructorInfo ctor, int i, out string detail)
        {
            SrCtorCensus.SetLevel(Ladder[i], Pure[i]); SrCtorCensus.Inited = delegate(Type x) { return 1; };
            string w;
            try { w = SrCtorCensus.Why(t, ctor); detail = SrCtorCensus.Detail(t); }
            catch (Exception e) { w = "census threw"; detail = "census threw " + e.GetType().Name; } // a type that does not load offline
            SrCtorCensus.SetLevel(1, false); SrCtorCensus.Inited = null;
            return w;
        }

        static bool Persistable(Type t)
        {
            try { foreach (Type i in t.GetInterfaces()) if (i.Name == "IPersistable") return true; } catch (Exception) { }
            return false;
        }
        static bool HasHook(Type t)
        {
            try
            {
                foreach (MethodInfo m in t.GetMethods(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic))
                    if (Array.IndexOf(Hooks, m.Name) >= 0 && m.DeclaringType != typeof(object)) return true;
            }
            catch (Exception) { }
            return false;
        }

        static Type Find(string name)
        {
            foreach (Assembly a in sAsms) { Type t = a.GetType(name, false); if (t != null) return t; }
            return typeof(object).Assembly.GetType(name, false) ?? typeof(Uri).Assembly.GetType(name, false) ?? Type.GetType(name, false);
        }
        public static Type Resolve(SrType e)
        {
            try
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
            }
            catch (Exception) { }
            return null;
        }

        // innermost refusal kind, for grouping
        public static string Root(string why, string detail)
        {
            if (why == null) return "pass";
            string d = detail ?? why;
            string[] kinds = { "static store", "static field address", "delegate", "virtual call", "native call", "call outside the chain", "indirect call", "type initializer of", "no IL body", "unresolved", "recursive call", "call depth", "census threw" };
            foreach (string k in kinds) if (d.StartsWith(k)) return (why.StartsWith("type initializer") ? "type initializer: " : "") + k;
            return d;
        }
        // the member a refusal names (for "what fixes it")
        public static string Target(string detail)
        {
            if (detail == null) return "";
            if (detail.StartsWith("type initializer of ")) { int c = detail.IndexOf(": "); return c < 0 ? detail : Target(detail.Substring(c + 2)); }
            int i = detail.IndexOf(" in ");
            return detail.StartsWith("static store ") ? detail.Substring(13, (i < 0 ? detail.Length : i) - 13)
                : detail.StartsWith("virtual call ") ? detail.Substring(13) : detail.StartsWith("call outside the chain ") ? detail.Substring(23)
                : detail.StartsWith("native call ") ? detail.Substring(12) : detail.StartsWith("delegate in ") ? detail.Substring(12) : detail;
        }

        // the level 4 reviewed generic helpers: every saved instantiation's parameterless constructor must pass a full scan
        // when member tokens are resolved with the generic arguments (level 3, so the list itself is not used)
        static bool ReviewedCheck(Tally all)
        {
            Dictionary<Type, long> inst = new Dictionary<Type, long>();
            foreach (Row r in all.Rows.Values)
                for (Type b = r.Type; b != null; b = b.BaseType)
                    if (b.IsGenericType && Array.IndexOf(SrCtorCensus.Reviewed, b.GetGenericTypeDefinition().FullName) >= 0) { long v; inst.TryGetValue(b, out v); inst[b] = v + r.Records; }
            bool ok = true; int n = 0;
            foreach (KeyValuePair<Type, long> kv in inst)
            {
                ConstructorInfo c = kv.Key.GetConstructor(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic, null, Type.EmptyTypes, null);
                SrCtorCensus.SetLevel(3, false); SrCtorCensus.GenericContext = true;
                string w = c == null ? "no parameterless constructor" : SrCtorCensus.CheckCtor(c);
                SrCtorCensus.GenericContext = false; SrCtorCensus.SetLevel(1, false);
                n++;
                if (w != null) { ok = false; Console.WriteLine("reviewed check FAIL " + kv.Key + " (" + kv.Value + " records): " + w); }
            }
            Console.WriteLine("reviewed check: " + n + " saved instantiations of " + SrCtorCensus.Reviewed.Length + " reviewed generic helpers, " + (ok ? "PASS" : "FAIL"));
            return ok;
        }
        static void Tops(Tally all)
        {
            List<Row> fails = new List<Row>();
            foreach (Row r in all.Rows.Values) if (r.Why[0] != null && r.Kind != "delegate" && r.Kind != "ipersistable") fails.Add(r);
            fails.Sort(delegate(Row x, Row y) { return y.Records.CompareTo(x.Records); });
            Console.WriteLine("top failing classes at R1 (records over all streams; first passing level, or what still blocks at the last level):");
            for (int i = 0; i < fails.Count && i < 40; i++)
            {
                Row r = fails[i]; int fp = r.FirstPass;
                Console.WriteLine("  " + r.Records + "\t" + r.Name + "\t[" + r.Asm + "]\t" + r.Why[0] + ": " + r.Detail[0] + "\t" + (fp >= 0 ? "passes at " + Tag[fp] : Tag[L - 1] + " still: " + r.Why[L - 1] + ": " + r.Detail[L - 1]) + (r.Hook ? "\thook" : ""));
            }
            for (int lv = 0; lv < L; lv += L - 1)
            {
                int l = lv;
                Group(all, "refusal kinds at " + Tag[l] + " (records):", l, delegate(Row r) { return Root(r.Why[l], r.Detail[l]); });
                Group(all, "blocking members at " + Tag[l] + " (records, top 25):", l, delegate(Row r) { return Target(r.Detail[l]); });
            }
            List<Row> hooks = new List<Row>();
            foreach (Row r in all.Rows.Values) if (r.Hook) hooks.Add(r);
            hooks.Sort(delegate(Row x, Row y) { return y.Records.CompareTo(x.Records); });
            StringBuilder sb = new StringBuilder("classes with a load hook (records, R1 verdict): ");
            for (int i = 0; i < hooks.Count && i < 12; i++) sb.Append(hooks[i].Name).Append(' ').Append(hooks[i].Records).Append(hooks[i].Why[0] == null ? " pass; " : " fail; ");
            Console.WriteLine(sb.ToString());
        }
        delegate string Key(Row r);
        static void Group(Tally all, string title, int level, Key key)
        {
            Dictionary<string, long> rec = new Dictionary<string, long>(); Dictionary<string, int> cls = new Dictionary<string, int>();
            foreach (Row r in all.Rows.Values)
            {
                if (r.Kind != "census" || r.Why[level] == null) continue;
                string k = key(r); long v; int c;
                rec.TryGetValue(k, out v); rec[k] = v + r.Records; cls.TryGetValue(k, out c); cls[k] = c + 1;
            }
            List<KeyValuePair<string, long>> l = new List<KeyValuePair<string, long>>(rec);
            l.Sort(delegate(KeyValuePair<string, long> x, KeyValuePair<string, long> y) { return y.Value.CompareTo(x.Value); });
            Console.WriteLine(title);
            for (int i = 0; i < l.Count && i < 25; i++) Console.WriteLine("  " + l[i].Value + "\t" + cls[l[i].Key] + " classes\t" + l[i].Key);
        }

        // ---- every concrete class of each script DLL (unweighted) ----
        static void Dlls()
        {
            foreach (Assembly a in sAsms)
            {
                Type[] ts;
                try { ts = a.GetTypes(); } catch (ReflectionTypeLoadException e) { ts = e.Types; }
                int n = 0, skipped = 0; int[] pass = new int[L];
                foreach (Type t in ts)
                {
                    if (t == null) { skipped++; continue; }
                    try
                    {
                        if (t.IsAbstract || t.IsInterface || t.IsGenericTypeDefinition || t.IsEnum || typeof(Delegate).IsAssignableFrom(t)) continue;
                        ConstructorInfo ctor = t.IsValueType ? null : t.GetConstructor(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic, null, Type.EmptyTypes, null);
                        if (!t.IsValueType && ctor == null) continue; // EA's loader needs a parameterless constructor [inferred]
                        string d; n++;
                        for (int i = 0; i < L; i++) if (Run(t, ctor, i, out d) == null) pass[i]++;
                    }
                    catch (Exception) { skipped++; }
                }
                StringBuilder sb = new StringBuilder("dll " + a.GetName().Name + ": " + n + " concrete classes (parameterless constructor) and value types; pass:");
                for (int i = 0; i < L; i++) sb.Append(" " + Tag[i] + " " + pass[i] + " (" + Pct(pass[i], n) + ")");
                Console.WriteLine(sb.Append("; types not loadable offline " + skipped).ToString());
            }
        }

        static void Csv(Tally all, string file)
        {
            StringBuilder sb = new StringBuilder("records,streams,class,assembly,kind,first_pass_level,why_R1,detail_R1,why_last,detail_last,hook\n");
            List<Row> l = new List<Row>(all.Rows.Values);
            l.Sort(delegate(Row x, Row y) { return y.Records.CompareTo(x.Records); });
            foreach (Row r in l)
                sb.Append(r.Records).Append(',').Append(r.Streams).Append(',').Append(Q(r.Name)).Append(',').Append(Q(r.Asm)).Append(',').Append(r.Kind).Append(',').Append(r.FirstPass)
                  .Append(',').Append(Q(r.Why[0])).Append(',').Append(Q(r.Detail[0])).Append(',').Append(Q(r.Why[L - 1])).Append(',').Append(Q(r.Detail[L - 1])).Append(',').Append(r.Hook ? 1 : 0).Append('\n');
            File.WriteAllText(file, sb.ToString());
        }
        static string Q(string s) { return s == null ? "" : "\"" + s.Replace("\"", "\"\"") + "\""; }

        // ---- self-test: a synthetic stream of known classes through the same counting path ----
        static int fails, checks;
        static void Check(bool ok, string what) { checks++; if (!ok) { fails++; Console.WriteLine("FAIL " + what); } }
        static int SelfTest()
        {
            sAsms.Add(typeof(T.COk).Assembly);
            T.Writer w = new T.Writer();
            int cOk = w.Class(typeof(T.COk), "D", 1), cStatic = w.Class(typeof(T.CStatic)), cPure = w.Class(typeof(T.CPure), "A", 9),
                cReads = w.Class(typeof(T.CReadsBad), "A", 9), cTypeof = w.Class(typeof(T.CTypeof)), cQueue = w.Class(typeof(T.CQueue)), cDel = w.Class(typeof(T.CDelegate));
            // records: COk x3, CStatic x2, CPure, CReadsBad, CTypeof, CQueue, CDelegate, and a boxed int (no constructor)
            int[] classes = { cOk, cOk, cOk, cStatic, cStatic, cPure, cReads, cTypeof, cQueue, cDel };
            foreach (int c in classes)
            {
                int id = w.Reserve(); int cc = c;
                w.Set(id, delegate(BinaryWriter b) { b.Write((byte)16); b.Write(cc); if (cc == cOk) b.Write(0); else if (cc == cPure || cc == cReads) b.Write(7); });
            }
            int box = w.Reserve(); w.Set(box, delegate(BinaryWriter b) { b.Write((byte)9); b.Write(5); });
            Tally t = Stream(w.Build(), new Tally());
            Console.WriteLine(Line("self-test", t));
            Check(t.N == 11 && t.NoCtor == 1 && t.Census == 10, "self-test: 11 records, 1 without a constructor, 10 census (" + t.N + ", " + t.NoCtor + ", " + t.Census + ")");
            long[] want = { 3, 5, 6, 6, 7, 8 }; // R1 COk x3; R2 adds CTypeof, CQueue; R3 CDelegate; R4 same; R5 CReadsBad (initializer ran); +pure CPure
            for (int i = 0; i < L; i++) Check(t.Pass[i] == want[i], "self-test: " + Tag[i] + " pass " + t.Pass[i] + ", want " + want[i]);
            Row s = t.Rows[typeof(T.CStatic).FullName];
            Check(s.FirstPass == -1 && Root(s.Why[0], s.Detail[0]) == "static store" && Target(s.Detail[0]).EndsWith("CStatic.N"), "self-test: CStatic never passes, root and target (" + Root(s.Why[0], s.Detail[0]) + ", " + Target(s.Detail[0]) + ")");
            Row ty = t.Rows[typeof(T.CTypeof).FullName];
            Check(ty.FirstPass == 1 && Root(ty.Why[0], ty.Detail[0]) == "type initializer: native call", "self-test: typeof in a type initializer passes at R2 (" + ty.FirstPass + ", " + Root(ty.Why[0], ty.Detail[0]) + ")");
            Check(Root("type initializer of X", "call outside the chain System.Console.WriteLine") == "type initializer: call outside the chain", "self-test: type initializer root");
            Check(Target("virtual call A.B.Go") == "A.B.Go" && Target("static store A.B.c in A.B..ctor") == "A.B.c" && Target("type initializer of A.B: native call C.D") == "C.D", "self-test: target parse");
            Console.WriteLine((fails == 0 ? "PASS" : "FAIL") + " " + checks + " checks, " + fails + " failed");
            return fails == 0 ? 0 : 1;
        }
    }
}
