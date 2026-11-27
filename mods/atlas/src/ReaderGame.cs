// Our own script stream reader in the game (docs/035 §4): EA's class decisions as the binder of StreamReader.cs, the
// slices inside loader A, and the swap of ScriptCore.LoadSaveManager.BeginLoadObjects that hands EA the finished graph.
//
// Switch: [PagedLots] OwnReader (native, atlas.ini), default 0; needs LoaderA=1. With 0 nothing here is installed. Used
// only inside loadA, which pages in only the dropped non-household lot (loader A's and the probe's refusals apply).
//   1  at loader A's call stage the script half reads the page's script stream with our reader, ReaderK records per
//      tick under ReaderBudgetUs; EA's call then gets our graph in BeginLoadObjects (fix-up records by EA's own code)
//   2  as 1, plus EA's full read of the same bytes, compared record by record (test only: EA's constructors run twice)
// Fallback to EA's reader: an unknown record (validation, before any constructor ran), stream bytes not available, the
// hook not in, or the stream EA opens differs from ours (then the hook runs EA's own read).
// Log: atlas:reader <code> lot=0x<id> ..., first 5 lines per code, then counted; per-tick trace only with Verbose=1.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using Sims3.SimIFace;

namespace Atlas
{
    public static class OwnReader
    {
        public const string kBuild = "reader-2"; // read back by the harness
        static string sHook;                     // null = not tried, "ok", else why it is not in
        static int sMode;
        static ScriptStreamReader sReader, sArmed;
        static EaBinder sBinder, sArmedBinder;
        static ulong sLot; static byte[] sBytes; static ulong sT0;
        static bool sBegun, sDone, sConsumed;
        // session counters
        static int cRuns, cReady, cConsumed, cFallback, cLateFallback, cMismatch, cUnused, cCompares, cCompareDiffs, cCompareFaults, cFaults, cSaveWaits;
        static long cWorstStepUs;
        static readonly Dictionary<string, int> sLines = new Dictionary<string, int>();

        static void Say(string code, ulong lot, string text)
        {
            int n; sLines.TryGetValue(code, out n); sLines[code] = n + 1;
            if (n < 5 || code == "summary") PagedLots.Say("atlas:reader " + code + " lot=0x" + lot.ToString("X16") + " " + text);
        }
        static int Suppressed() { int s = 0; foreach (KeyValuePair<string, int> e in sLines) if (e.Key != "summary" && e.Value > 5) s += e.Value - 5; return s; }

        // ---- install: before the first world load compiles BeginLoadObjects ----
        public static void Install(string where)
        {
            if (sHook != null) return;
            if (!AtlasNative.Decided("reader", AtlasNative.kReader, delegate { Install("ready"); })) return; // not known yet (docs/031 §16.2): retried
            if (!AtlasNative.Has(AtlasNative.kReader)) { sHook = "off"; return; } // decided off: never call a missing internal call (AtlasNative.cs)
            try { if (Native.OwnReader(5) == 0) return; sMode = Native.OwnReader(0); } catch (Exception) { return; } // native half not registered or its switches not read yet (loader A installs late): try later
            if (sMode == 0) { sHook = "off"; Say("hook", 0, "OwnReader=0: nothing installed (" + kBuild + ")"); return; }
            CtorRules(Native.OwnReader(6));
            string why = EaBinder.Init();
            if (why == null) why = FreezeSwap.Patch(typeof(ScriptCore.LoadSaveManager), "BeginLoadObjects", new Type[] { typeof(uint), typeof(uint) }, typeof(OwnReader), "BeginHook", "BeginOrig");
            sHook = why ?? "ok";
            Say("hook", 0, (why == null ? "ok" : "REFUSED " + why + ": OwnReader acts as 0") + " at " + where + ", mode " + sMode + ", K " + Native.OwnReader(2) + ", budget " + Native.OwnReader(1) + " us, Verbose " + Native.OwnReader(3) + ", ctor rules " + SrCtorCensus.Level + " (" + kBuild + ")");
        }

        // [PagedLots] CtorRules (docs/035 §10): the census level; at 5 the native Mono check says which type initializers ran
        internal static void CtorRules(int level)
        {
            SrCtorCensus.SetLevel(level, false);
            SrCtorCensus.Inited = SrCtorCensus.Level >= 5 ? new SrInited(Inited) : null;
        }
        static int Inited(Type t)
        {   // Mono keeps a nested class's namespace empty; a name that does not match reads as unknown (= not run)
            if (!AtlasNative.Has(AtlasNative.kReader)) return -1; // unknown: never call a missing internal call (AtlasNative.cs)
            return Native.ClassInited(t.TypeHandle.Value, t.Name, t.IsNested ? "" : (t.Namespace ?? ""));
        }

        static long MicrosL() { return AtlasNative.Has(AtlasNative.kP1) ? (long)Native.Micros() : 0; }
        static bool On { get { return sHook == "ok" && sMode != 0; } }

        // ---- inside loadA's tick loop: true = this tick went to the reader (no LoadAStep) ----
        // saving: a save is starting or writing (no reader work then: loader A's call also waits for the save, LoadASaveDrain);
        // hurry: a household, selected or unknown-scope Sim near or referring to the lot (PagedLots.HurryReason)
        public static bool Tick(ulong lot, bool saving, string hurry)
        {
            if (!On || sDone || !AtlasNative.Has(AtlasNative.kReader)) return false;
            if (Native.LoadAState() != 2) return false;
            if (saving || Native.OwnReader(4) != 0) { cSaveWaits++; return false; }
            try
            {
                if (!sBegun) { Begin(lot); if (sDone) return false; }
                if (hurry != null)
                {
                    sReader.Step(int.MaxValue, long.MaxValue);
                    Say("hurry", lot, "a hurry (" + hurry + "): the rest read in one tick");
                }
                else
                {
                    sReader.Step(Native.OwnReader(2), Native.OwnReader(1));
                    if (Native.OwnReader(3) != 0) Say("trace", lot, "stage " + ScriptStreamReader.StageNames[sReader.Stage] + " cursor " + sReader.Cursor + " steps " + sReader.Steps + " worst " + sReader.MaxStepUs + " us");
                }
                if (!sReader.Busy) Ready(lot);
                return !sDone;
            }
            catch (Exception e) { cFaults++; Say("fault", lot, "in the reader tick: " + e.GetType().Name + ": " + e.Message + " (EA's read takes over)"); Drop(); sDone = true; return false; }
        }

        static void Begin(ulong lot)
        {
            sBegun = true; sLot = lot; cRuns++; sT0 = Native.Micros(); sConsumed = false;
            int n = Native.ScriptStream(null, 0);
            if (n >= 0 || n < -(1 << 28)) { cFallback++; Say("fallback", lot, "no stream bytes (code " + n + "): EA's reader"); sDone = true; return; }
            byte[] b = new byte[-n];
            int got = Native.ScriptStream(b, b.Length);
            if (got != b.Length || b.Length < 28 || BitConverter.ToInt32(b, 4) != 1397375567) { cFallback++; Say("fallback", lot, "stream copy " + got + " of " + b.Length + " bytes or no tag: EA's reader"); sDone = true; return; }
            sBytes = b; sBinder = new EaBinder(b);
            sReader = new ScriptStreamReader(b, sBinder, MicrosL);
            Say("begin", lot, b.Length + " bytes, fetched in " + ((Native.Micros() - sT0) / 1000.0).ToString("F2") + " ms, K " + Native.OwnReader(2) + ", budget " + Native.OwnReader(1) + " us");
        }

        static void Ready(ulong lot)
        {
            sDone = true;
            ScriptStreamReader r = sReader;
            sBinder.CloseClassReader();
            if (r.Stage != ScriptStreamReader.SReady)
            {
                if (r.FailStage >= ScriptStreamReader.SPrecreate)
                {   // constructors of our classes (census-safe only, SrCtorCensus) already ran on objects EA will build again
                    cLateFallback++;
                    Say("late-fallback", lot, "record " + r.WhyRecord + ": " + r.Why + " in stage " + ScriptStreamReader.StageNames[r.FailStage] + " (our objects built so far are dropped; EA's reader)");
                }
                else
                {
                    cFallback++;
                    Say("fallback", lot, "record " + r.WhyRecord + ": " + r.Why + " in stage " + (r.FailStage < 0 ? "?" : ScriptStreamReader.StageNames[r.FailStage]) + " (no constructor of ours ran; EA's reader)");
                }
                Drop(); return;
            }
            cReady++; if (r.MaxStepUs > cWorstStepUs) cWorstStepUs = r.MaxStepUs;
            sArmed = r; sArmedBinder = sBinder;
            Say("ready", lot, r.N + " records, " + r.ClassCount + " classes, " + r.Steps + " ticks, worst tick " + (r.MaxStepUs / 1000.0).ToString("F2") + " ms, stage ms header+classes "
                + ((r.StageUs[0] + r.StageUs[1]) / 1000.0).ToString("F2") + " validate " + (r.StageUs[2] / 1000.0).ToString("F2") + " precreate " + (r.StageUs[3] / 1000.0).ToString("F2")
                + " create " + (r.StageUs[4] / 1000.0).ToString("F2") + "; fix-up records " + r.FixRecords + " (" + sBinder.FixClassSummary() + "), deferred " + r.Deferred + ", patches " + r.Patches + ", swallowed " + r.Swallowed);
        }

        static void Drop() { sReader = null; sBinder = null; sBytes = null; sArmed = null; sArmedBinder = null; }

        // after loadA's loop (also on abort): summary; a graph nobody took is dropped
        public static void End(ulong lot, int rc)
        {
            if (!sBegun || !AtlasNative.Has(AtlasNative.kReader)) { sDone = false; return; }
            if (sArmed != null && !sConsumed) { cUnused++; Say("unused", lot, "the graph was ready but EA's call did not ask for it (loadA " + rc + "): dropped"); }
            Say("summary", lot, "run: " + (sConsumed ? "our graph" : "EA's reader") + ", loadA " + rc + ", wall " + ((Native.Micros() - sT0) / 1000.0).ToString("F2") + " ms; session runs " + cRuns + ", ready " + cReady + ", consumed " + cConsumed
                + ", fallback " + cFallback + ", late fallback " + cLateFallback + ", mismatch " + cMismatch + ", unused " + cUnused + ", faults " + cFaults + ", save waits " + cSaveWaits
                + ", compares " + cCompares + ", compare diffs " + cCompareDiffs + ", compare faults " + cCompareFaults + ", census unsafe " + SrCtorCensus.Unsafe + " of " + SrCtorCensus.Checked + " (ctor rules " + SrCtorCensus.Level
                + ", initializers ran " + SrCtorCensus.InitYes + ", not yet " + SrCtorCensus.InitNo + ", unknown " + SrCtorCensus.InitUnknown + ", native faults " + Native.OwnReader(10) + "), worst tick " + (cWorstStepUs / 1000.0).ToString("F2") + " ms, lines suppressed " + Suppressed());
            Drop(); sBegun = false; sDone = false;
        }

        // ---- the swap: EA's BeginLoadObjects, with our graph when it is armed for exactly this stream ----
        public static void BeginHook(uint streamHandle, uint nativeReaderHandle)
        {
            ScriptStreamReader r = sArmed; EaBinder eb = sArmedBinder; byte[] mine = sBytes;
            sArmed = null; sArmedBinder = null;
            float ww = 0, wh = 0;
            if (r != null && !AtlasNative.Has(AtlasNative.kReader)) { try { Rect e = World.GetTerrainExtents(); ww = e.Width; wh = e.Height; } catch (Exception) { } }
            int path = GuardCore.ReaderPath(r != null, r == null || AtlasNative.Has(AtlasNative.kReader), GuardCore.AtlasWorld(ww, wh));
            if (path == GuardCore.kRefuse)
            {   // G-686: our reader was armed but its calls are gone; EA's body could garble a world larger than any EA world
                cFaults++; AtlasNative.Say("atlas:reader REFUSED load: reader armed, " + AtlasNative.Missing(AtlasNative.kReader) + ", Atlas world " + ww + " x " + wh + " m: neither our reader nor EA's body runs");
                return;
            }
            if (path == GuardCore.kEa) { BeginOrig(streamHandle, nativeReaderHandle); return; }
            ulong t0 = Native.Micros();
            FastStreamReader fs = new FastStreamReader(streamHandle);
            byte[] theirs = null;
            try { theirs = fs.ToArray(); } catch (Exception) { }
            bool same = theirs != null && theirs.Length == mine.Length;
            for (int i = 0; same && i < mine.Length; i++) same = theirs[i] == mine[i];
            try { fs.Seek(0, System.IO.SeekOrigin.Begin); } catch (Exception) { same = false; }
            if (!same)
            {   // EA's own body, untouched statics: it opens its own reader on the handle (ours is left unread, not disposed: EA's disposes the handle once)
                cMismatch++; Say("mismatch", sLot, "EA opened another stream (" + (theirs == null ? -1 : theirs.Length) + " bytes, ours " + mine.Length + "): EA's read");
                BeginOrig(streamHandle, nativeReaderHandle);
                return;
            }
            EaBinder.SetNativeReader(nativeReaderHandle);
            ScriptCore.PersistReader ea = new ScriptCore.PersistReader();
            try
            {
                ScriptCore.PersistReader full = null;
                if (sMode == 2)
                {   // EA's full read of the same bytes, with itself as the group reader while it loads (as BeginLoadObjects would)
                    full = new ScriptCore.PersistReader();
                    EaBinder.SetGroupReader(full);
                    try { using (FastStreamReader c = new FastStreamReader(mine)) full.Load(c, null); }
                    catch (Exception e) { cCompareFaults++; Say("compare", sLot, "EA's full read threw " + e.GetType().Name + ": " + e.Message); full = null; }
                }
                EaBinder.SetGroupReader(ea);
                eb.Attach(ea, fs, r);
                r.Finish();
                sConsumed = true; cConsumed++;
                Say("consumed", sLot, "finish " + ((Native.Micros() - t0) / 1000.0).ToString("F2") + " ms: fix-up precreate " + r.FinishFixPre + ", EA creates " + r.FinishFixCreate + ", patches " + r.FinishPatched + ", swallowed " + r.FinishSwallowed);
                if (full != null)
                {
                    cCompares++;
                    try { Compare(full, r); } catch (Exception e) { cCompareFaults++; Say("compare", sLot, "the compare threw " + e.GetType().Name + ": " + e.Message); }
                    full.Dispose();
                }
                else if (sMode == 2) PagedLots.Say("atlas:reader compare-result lot=0x" + sLot.ToString("X16") + " " + r.N + " records, EA's full read failed: FAIL");
            }
            catch (Exception e) { cFaults++; Say("fault", sLot, "in the hook: " + e.GetType().Name + ": " + e.Message + " (the lot may be partly read; verify decides)"); }
            finally { fs.Dispose(); }
            EaBinder.SetGroupReader(ea);
            EaBinder.SetTaskStates(ea);
        }
        public static void BeginOrig(uint streamHandle, uint nativeReaderHandle) { cFaults++; } // stub: receives EA's body

        // ---- compare (mode 2): EA's graph against ours, record by record; references by record index ----
        static void Compare(ScriptCore.PersistReader ea, ScriptStreamReader r)
        {
            object[][] et = EaBinder.Tables(ea);
            Dictionary<object, int> ia = Index(et, r.N), ib = Index(r.Tables, r.N);
            int diffs = 0;
            for (int i = 0; i < r.N; i++)
            {
                string d = Eq(et[i >> 8][i & 0xFF], r.Tables[i >> 8][i & 0xFF], ia, ib, true, 0);
                if (d == null) continue;
                if (diffs++ < 10) Say("compare", sLot, "record " + i + " differs: " + d);
            }
            cCompareDiffs += diffs;
            PagedLots.Say("atlas:reader compare-result lot=0x" + sLot.ToString("X16") + " " + r.N + " records, " + diffs + " differ: " + (diffs == 0 ? "PASS" : "FAIL"));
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
            if (depth > 6) return null;
            Type t = x.GetType();
            if (t.IsPrimitive || t.IsEnum || x is string || x is DateTime || x is Type || x is decimal || x is ResourceKey) return x.Equals(y) ? null : x + " vs " + y;
            if (!top && !t.IsValueType)
            {
                int i, j; bool hx = ia.TryGetValue(x, out i), hy = ib.TryGetValue(y, out j);
                if (hx || hy) return hx && hy && i == j ? null : "reference to record " + (hx ? i : -1) + " vs " + (hy ? j : -1);
                if (!(x is IEnumerable) && !(x is Delegate)) return null; // live objects outside the stream (tokens): identity is EA's, not ours to walk
            }
            if (x is Delegate) { Delegate p = (Delegate)x, q = (Delegate)y; return p.Method != q.Method ? "delegate method" : Eq(p.Target, q.Target, ia, ib, false, depth + 1); }
            if (x is IEnumerable)
            {
                IEnumerator a = ((IEnumerable)x).GetEnumerator(), b = ((IEnumerable)y).GetEnumerator();
                for (int k = 0; ; k++)
                {
                    bool ma = a.MoveNext(), mb = b.MoveNext();
                    if (ma != mb) return "count differs at " + k;
                    if (!ma) return null;
                    string d = Eq(a.Current, b.Current, ia, ib, false, depth + 1);
                    if (d != null) return "[" + k + "] " + d;
                }
            }
            for (Type c = t; c != null && c != typeof(object); c = c.BaseType)
                foreach (FieldInfo f in c.GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
                {
                    string d = Eq(f.GetValue(x), f.GetValue(y), ia, ib, false, depth + 1);
                    if (d != null) return f.Name + ": " + d;
                }
            return null;
        }
    }

    // EA's per-class decisions (ScriptCore.PersistedClass.Read on the class table) and EA's per-record code for fix-ups
    public sealed class EaBinder : ISrBinder
    {
        const BindingFlags kAll = BindingFlags.Instance | BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;
        static Type tPc, tPfi, tMode;
        static MethodInfo mPcRead, mLookupField, mTypeCode, mLoadObject;
        static FieldInfo fType, fCtor, fPersistable, fFields, fFast, fFormatter, fMarshaler, fPfiInfo;
        static FieldInfo fReader, fCount, fTables, fOffsets, fKeys, fClasses, fVersion, fNative, fGroup, fTasks;
        static object oPre, oRef, oCreate;

        // null when every EA member was found
        public static string Init()
        {
            try
            {
                Assembly sc = typeof(ScriptCore.PersistReader).Assembly;
                tPc = sc.GetType("ScriptCore.PersistedClass"); tPfi = sc.GetType("ScriptCore.PersistedFieldInfo");
                tMode = typeof(ScriptCore.PersistReader).GetNestedType("ObjectLoadMode", kAll);
                Type tPersist = sc.GetType("ScriptCore.Persist"), tPr = typeof(ScriptCore.PersistReader), tLsm = typeof(ScriptCore.LoadSaveManager);
                if (tPc == null || tPfi == null || tMode == null || tPersist == null) return "EA type not found";
                mPcRead = tPc.GetMethod("Read", kAll, null, new Type[] { typeof(FastStreamReader), typeof(int) }, null);
                mLookupField = tPersist.GetMethod("LookupField", kAll, null, new Type[] { typeof(Type), typeof(string) }, null);
                foreach (MethodInfo m in tPersist.GetMethods(kAll)) if (m.Name == "GetPersistedTypeCode" && m.GetParameters().Length == 2) mTypeCode = m;
                mLoadObject = tPr.GetMethod("LoadObject", kAll, null, new Type[] { typeof(int), tMode }, null);
                fType = tPc.GetField("mType", kAll); fCtor = tPc.GetField("mCtor", kAll); fPersistable = tPc.GetField("mPersistable", kAll); fFields = tPc.GetField("mFields", kAll);
                fFast = tPc.GetField("mFastFields", kAll); fFormatter = tPc.GetField("mCustomFormatter", kAll); fMarshaler = tPc.GetField("mGroupMarshaler", kAll); fPfiInfo = tPfi.GetField("mFieldInfo", kAll);
                fReader = tPr.GetField("mReader", kAll); fCount = tPr.GetField("mObjectCount", kAll); fTables = tPr.GetField("mObjectTables", kAll); fOffsets = tPr.GetField("mObjectOffsetTables", kAll);
                fKeys = tPr.GetField("mResourceKeyTable", kAll); fClasses = tPr.GetField("mClasses", kAll); fVersion = tPr.GetField("mVersion", kAll);
                fNative = tLsm.GetField("sNativeReader", kAll); fGroup = tLsm.GetField("mObjectGroupReader", kAll); fTasks = tLsm.GetField("sTaskStates", kAll);
                foreach (object o in new object[] { mPcRead, mLookupField, mTypeCode, mLoadObject, fType, fCtor, fPersistable, fFields, fFast, fFormatter, fMarshaler, fPfiInfo,
                    fReader, fCount, fTables, fOffsets, fKeys, fClasses, fVersion, fNative, fGroup, fTasks }) if (o == null) return "EA member not found";
                oPre = Enum.ToObject(tMode, 0); oRef = Enum.ToObject(tMode, 1); oCreate = Enum.ToObject(tMode, 2);
                return null;
            }
            catch (Exception e) { return "EA members: " + e.GetType().Name; }
        }

        readonly byte[] bytes; FastStreamReader cls; Array eaClasses; ResourceKey[] keys;
        ScriptCore.PersistReader engine; object[][] tab; int[][] off;
        readonly Dictionary<string, int> fixWhy = new Dictionary<string, int>();
        public EaBinder(byte[] b) { bytes = b; }

        public Type KeyType { get { return typeof(ResourceKey); } }
        public void Keys(uint[] t, uint[] g, ulong[] i) { keys = new ResourceKey[t.Length]; for (int k = 0; k < t.Length; k++) keys[k] = new ResourceKey(i[k], t[k], g[k]); }
        public object Key(int i) { return keys[i]; }
        public object DefaultKey() { return default(ResourceKey); }

        public void Bind(SrClass c, int index, int version)
        {
            if (cls == null) { cls = new FastStreamReader(bytes); eaClasses = Array.CreateInstance(tPc, 0); }
            if (eaClasses.Length == 0) eaClasses = Array.CreateInstance(tPc, BitConverter.ToInt32(bytes, 8));
            cls.Seek(c.Start, System.IO.SeekOrigin.Begin);
            object pc = Activator.CreateInstance(tPc, true);
            mPcRead.Invoke(pc, new object[] { cls, version });
            eaClasses.SetValue(pc, index);
            Type t = (Type)fType.GetValue(pc);
            c.Type = t; c.Persistable = (bool)fPersistable.GetValue(pc); c.Ctor = (ConstructorInfo)fCtor.GetValue(pc);
            object fmt = fFormatter.GetValue(pc);
            if (fmt != null) { Formatter(c, fmt, pc); return; }
            if (fMarshaler.GetValue(pc) != null) { Fix(c, "group marshaler"); return; }
            if (t == null) { c.Kind = SrClass.KNull; return; }
            c.Kind = t.IsValueType ? SrClass.KValue : SrClass.KPlain;
            if (SrCtorCensus.Why(t, t.IsValueType ? null : c.Ctor) != null) { Fix(c, "constructor census"); return; }
            if (c.FieldNames == null) return;
            // EA: the leading fast fields are read natively (their FieldInfo is no longer kept), the rest from mFields
            Array fast = (Array)fFast.GetValue(pc), rest = (Array)fFields.GetValue(pc);
            int k = fast == null ? 0 : fast.Length, n = c.FieldNames.Length;
            if (rest == null || rest.Length != n - k) { Fix(c, "field table shape"); return; }
            c.Fi = new FieldInfo[n]; c.Unnull = new Type[n];
            for (int f = 0; f < n; f++)
            {
                FieldInfo fi = f < k ? (FieldInfo)mLookupField.Invoke(null, new object[] { t, c.FieldNames[f] }) : (FieldInfo)fPfiInfo.GetValue(rest.GetValue(f - k));
                if (fi == null && LoadFieldAttribute.FindLoadMethod(t, c.FieldNames[f]) != null) { Fix(c, "load method field"); return; }
                c.Fi[f] = fi;
                if (fi != null) c.Unnull[f] = fi.FieldType.IsGenericType && fi.FieldType.GetGenericTypeDefinition() == typeof(Nullable<>) ? fi.FieldType.GetGenericArguments()[0] : fi.FieldType;
            }
        }

        void Formatter(SrClass c, object fmt, object pc)
        {
            Type ft = fmt.GetType();
            string n = ft.IsGenericType ? ft.GetGenericTypeDefinition().FullName : ft.FullName;
            Type t = c.Type;
            switch (n)
            {
                case "ScriptCore.StringFormatter": c.Kind = SrClass.KString; return;
                case "ScriptCore.ArrayListFormatter": c.Kind = SrClass.KArrayList; c.ElemArray = typeof(object[]); return;
                case "ScriptCore.ListFormatter`1": case "ScriptCore.QueueFormatter`1": case "ScriptCore.StackFormatter`1":
                    {
                        Type e = t.GetGenericArguments()[0];
                        c.ElemArray = Array.CreateInstance(e, 0).GetType();
                        c.Kind = n == "ScriptCore.ListFormatter`1" ? SrClass.KList : n == "ScriptCore.QueueFormatter`1" ? SrClass.KQueue : SrClass.KStack;
                        if (c.Kind != SrClass.KList) c.Adder = t.GetMethod(c.Kind == SrClass.KQueue ? "Enqueue" : "Push", new Type[] { e });
                        if (c.Kind != SrClass.KList && c.Adder == null) Fix(c, "no adder");
                        return;
                    }
                case "ScriptCore.DictionaryFormatter`2": case "ScriptCore.SortedListFormatter`2":
                    {
                        Type[] g = t.GetGenericArguments();
                        c.KeyCode = Code(g[0]); c.ValCode = Code(g[1]); c.Kind = SrClass.KDict; return;
                    }
            }
            Fix(c, fmt == pc ? "IPersistable" : ft.Name);
        }
        static byte Code(Type t)
        {   // EA's static code for a dictionary entry, with an inline instance read as a reference (as ReadField does)
            byte b = Convert.ToByte(mTypeCode.Invoke(null, new object[] { t, null }));
            return b == 16 || b == 17 ? (byte)1 : b;
        }
        void Fix(SrClass c, string why) { c.Kind = SrClass.KFix; c.FixWhy = why; int v; fixWhy.TryGetValue(why, out v); fixWhy[why] = v + 1; }
        public string FixClassSummary()
        {
            List<string> l = new List<string>();
            foreach (KeyValuePair<string, int> e in fixWhy) l.Add(e.Key + " " + e.Value);
            return l.Count == 0 ? "no fix-up classes" : "fix-up classes: " + string.Join(", ", l.ToArray());
        }
        public void CloseClassReader() { if (cls != null) { try { cls.Dispose(); } catch (Exception) { } cls = null; } }

        // ---- Finish: EA's reader on our tables ----
        public void Attach(ScriptCore.PersistReader ea, FastStreamReader fs, ScriptStreamReader r)
        {
            fReader.SetValue(ea, fs); fCount.SetValue(ea, r.N); fTables.SetValue(ea, r.Tables); fOffsets.SetValue(ea, r.Offsets);
            fKeys.SetValue(ea, keys); fVersion.SetValue(ea, r.Version);
            fClasses.SetValue(ea, eaClasses ?? Array.CreateInstance(tPc, 0));
            engine = ea; tab = r.Tables; off = r.Offsets;
        }
        public void FixPrecreate(int i) { mLoadObject.Invoke(engine, new object[] { i, oPre }); }
        public void FixCreate(int i) { mLoadObject.Invoke(engine, new object[] { i, oCreate }); }
        public object FixResolve(int j)
        {
            object o = tab[j >> 8][j & 0xFF];
            return o != null || off[j >> 8][j & 0xFF] < 0 ? o : mLoadObject.Invoke(engine, new object[] { j, oRef });
        }

        // LoadSaveManager's statics, as EA's BeginLoadObjects sets them
        public static void SetNativeReader(uint h) { fNative.SetValue(null, new ScriptCore.NativePersistReader(h)); }
        public static void SetGroupReader(ScriptCore.PersistReader r) { fGroup.SetValue(null, r); }
        public static void SetTaskStates(ScriptCore.PersistReader r)
        {
            object ts = r.GetObjectByType(fTasks.FieldType);
            if (ts != null) fTasks.SetValue(null, ts);
        }
        public static object[][] Tables(ScriptCore.PersistReader r) { return (object[][])fTables.GetValue(r); }
    }
}
