// AtlasCawHost: runs the Create a World tool inside our own 32-bit .NET 2.0 process and drives it from a step file.
// It loads CAW.exe (from its own folder, a COPY of the tool) as an assembly, starts a watchdog thread and a UI timer,
// then calls CAW's own Main, so the engine start-up is CAW's unchanged. Steps run on the UI thread between frames and
// reach the main form and the world object by reflection only: nothing here references or contains EA code.
// Built by `node tools/caw/caw-setup.ts host` with the .NET Framework 3.5 csc (C# 3, CLR 2). docs/009.
//   AtlasCawHost.exe [CAW args...]   with ATLAS_CAW_SCRIPT=<steps.tsv> ATLAS_CAW_LOG=<host.log> [ATLAS_CAW_DISMISS=<regex>]
//   [ATLAS_CAW_GAME_DIR=<game folder>] in the environment
// Step file: one step per line, `op<TAB>key=value<TAB>...` (caw-run.ts writes it from the job JSON).
// Log lines: `<local ISO time> <kind> key=value ...`; values with spaces are JSON-style quoted (caw-run.ts parses them).
using System;
using System.Collections;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;

static class AtlasCawHost
{
    const BindingFlags BF = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.Static | BindingFlags.FlattenHierarchy;
    const int DefaultStepTimeoutS = 600;

    static StreamWriter sLog;
    static readonly object sLogLock = new object();
    static string[] sSteps = new string[0];
    static int sNext;                     // index of the next step
    static volatile bool sBusy;           // a step is running on the UI thread
    static volatile int sStepNo;          // 1-based number of the running or last step
    static DateTime sStepStart;
    static volatile int sStepTimeoutS;
    static DateTime sWaitUntil = DateTime.MinValue;
    static volatile bool sReady;
    static volatile IntPtr sMain = IntPtr.Zero;
    static uint sUiThread;
    static Regex sDismiss;
    static Assembly sCaw;
    static Type sFormT;
    static object sForm;
    static readonly DateTime sStart = DateTime.Now;
    static System.Windows.Forms.Timer sTimer;
    static string sGameDir;               // ATLAS_CAW_GAME_DIR: the real game folder when the registry names a missing one
    static string sStaleDir;
    static RegQueryDelegate sRegHook;     // kept alive: the engine DLL's import slot points at it
    static int sRegHits, sRegSeen, sExeHits;

    [STAThread]
    static int Main(string[] args)
    {
        // Options come from the environment, never the command line: the engine parses the process command line itself
        // (its locale option is "-l:<name>", read by the native side too), so the command line carries only CAW's own arguments.
        string script = System.Environment.GetEnvironmentVariable("ATLAS_CAW_SCRIPT");
        string logPath = System.Environment.GetEnvironmentVariable("ATLAS_CAW_LOG") ?? "atlas-caw-host.log";
        string dismiss = System.Environment.GetEnvironmentVariable("ATLAS_CAW_DISMISS");
        if (!string.IsNullOrEmpty(dismiss)) sDismiss = new Regex(dismiss, RegexOptions.IgnoreCase | RegexOptions.Singleline);
        sGameDir = System.Environment.GetEnvironmentVariable("ATLAS_CAW_GAME_DIR");
        if (sGameDir == "") sGameDir = null;
        string[] cawArgs = args;
        sLog = new StreamWriter(new FileStream(logPath, FileMode.Append, FileAccess.Write, FileShare.ReadWrite), new UTF8Encoding(false));
        sLog.AutoFlush = true;
        int code = 70;
        try
        {
            if (script != null) sSteps = Array.FindAll(File.ReadAllLines(script), delegate(string l) { return l.Trim().Length > 0; });
            string dir = AppDomain.CurrentDomain.BaseDirectory;
            Log("host", "start", "version", "1", "pid", Process.GetCurrentProcess().Id, "steps", sSteps.Length, "dir", dir);
            sCaw = Assembly.LoadFrom(Path.Combine(dir, "CAW.exe"));
            sFormT = sCaw.GetType("WorldBuilderCS.WorldBuilderMainForm", true);
            sUiThread = GetCurrentThreadId();
            sVeh = OnNativeException;
            AddVectoredExceptionHandler(1, sVeh);
            if (sGameDir != null) HookInstallDir(dir);
            AppDomain.CurrentDomain.UnhandledException += delegate(object s, UnhandledExceptionEventArgs e) { Log("exception", "unhandled", "text", Short(e.ExceptionObject)); };
            Thread dog = new Thread(Watchdog);
            dog.IsBackground = true;
            dog.Start();
            code = (int)sFormT.GetMethod("Main", BF).Invoke(null, new object[] { cawArgs });
        }
        catch (Exception e)
        {
            Log("exception", "main", "text", Short(e));
        }
        Log("host", "exit", "code", code, "stepsDone", sNext, "steps", sSteps.Length);
        return code;
    }

    // ---- step runner (UI thread) ----

    static void Tick(object sender, EventArgs e)
    {
        if (sBusy) return;
        if (sForm == null)
        {
            sForm = sFormT.GetProperty("Instance", BF).GetValue(null, null);
            if (sForm == null) return;
        }
        Form f = (Form)sForm;
        if (!f.Visible || !(bool)GetF(sForm, "mbRunning")) return;
        if (!sReady)
        {
            sMain = f.Handle;
            sReady = true;
            Log("host", "ready", "ms", (long)(DateTime.Now - sStart).TotalMilliseconds, "title", f.Text);
        }
        if (sNext >= sSteps.Length || DateTime.Now < sWaitUntil) return;
        string[] parts = sSteps[sNext].Split('\t');
        Dictionary<string, string> a = new Dictionary<string, string>();
        for (int i = 1; i < parts.Length; i++)
        {
            int eq = parts[i].IndexOf('=');
            if (eq > 0) a[parts[i].Substring(0, eq)] = parts[i].Substring(eq + 1);
        }
        string op = parts[0].Trim();
        sStepNo = ++sNext;
        sStepTimeoutS = a.ContainsKey("timeoutS") ? int.Parse(a["timeoutS"]) : DefaultStepTimeoutS;
        sStepStart = DateTime.Now;
        sBusy = true;
        Log("step", "begin", "n", sStepNo, "op", op);
        string detail = "";
        bool ok;
        try { ok = RunStep(op, a, out detail); }
        catch (Exception ex) { ok = false; detail = Short(ex is TargetInvocationException && ex.InnerException != null ? ex.InnerException : ex); }
        Log("step", "end", "n", sStepNo, "op", op, "ok", ok ? 1 : 0, "ms", (long)(DateTime.Now - sStepStart).TotalMilliseconds, "detail", detail);
        sBusy = false;
        if (!ok && op != "close")
        {
            // fail fast: skip the rest and close CAW without a save prompt
            Log("host", "abort", "afterStep", sStepNo);
            sNext = sSteps.Length;
            Close();
        }
    }

    static bool RunStep(string op, Dictionary<string, string> a, out string detail)
    {
        detail = "";
        object world = GetF(sForm, "mWorld");
        switch (op)
        {
            case "new": return NewWorld(a["image"], Num(a, "heightScale", 100f), out detail);
            case "open":
                Call(sForm, "LoadWorldFile", a["path"]);
                detail = Info();
                return true;
            case "save": return Save(world, a.ContainsKey("path") ? a["path"] : null, out detail);
            case "info":
                detail = Info();
                return world != null;
            case "lot": return PlaceLot(world, a, out detail);
            case "layer":
            {
                // World Layers panel > right click the world > Add Layer, then make the new layer the active one (lots go to the active layer)
                object ctl = GetF(sForm, "mWorldLayersControl");
                object root = Item(GetP(GetF(ctl, "mTreeControl"), "Nodes"), 0);
                List<object> before = new List<object>(), after = new List<object>();
                LayerNodes(root, before);
                SetF(ctl, "mContextMenuNode", root);
                Call(ctl, "OnAddLayerToWorld", null, null);
                LayerNodes(root, after);
                object added = after.Find(delegate(object n) { return !before.Contains(n); });
                if (added == null) { detail = "no new layer node (layer nodes: " + after.Count + ")"; return false; }
                Call(ctl, "SetActiveLayer", added);
                detail = "layerNodes=" + after.Count + " active=" + GetP(added, "Text");
                return GetF(ctl, "mActiveLayer") == added;
            }
            case "call":
            {
                object target = a["target"] == "form" ? sForm : a["target"] == "terrain" ? Call(world, "GetTerrain") : world;
                List<object> args = new List<object>();
                for (int i = 0; a.ContainsKey("a" + i); i++) args.Add(a["a" + i]);
                object r = Call(target, a["method"], args.ToArray());
                detail = "ret=" + (r == null ? "null" : r.ToString());
                return !(r is bool) || (bool)r;
            }
            case "sea":
            {
                // what CAW's sea level command does (edit mode around the set, whole world updated)
                object sea = Call(world, "GetSea");
                Call(sea, "BeginEditMode");
                Call(sea, "SetSeaLevel", Num(a, "level", 0f));
                Call(sea, "EndEditMode", true, 0, 0, 0, 0);
                detail = "seaLevel=" + Call(sea, "GetSeaLevel");
                return true;
            }
            case "camera":
            {
                MethodInfo set = Method(world.GetType(), "SetCameraParams", 2);
                Type v3 = set.GetParameters()[0].ParameterType.GetElementType();
                // the managed wrappers of both camera calls always return false, so the result is judged by reading the camera back
                set.Invoke(world, new object[] { V3(v3, Num(a, "x", 0f), Num(a, "y", 0f), Num(a, "z", 0f)), V3(v3, Num(a, "tx", 0f), Num(a, "ty", 0f), Num(a, "tz", 0f)) });
                object[] got = new object[] { Activator.CreateInstance(v3), Activator.CreateInstance(v3) };
                Method(world.GetType(), "GetCameraParams", 2).Invoke(world, got);
                float gx = (float)v3.GetField("x").GetValue(got[0]), gy = (float)v3.GetField("y").GetValue(got[0]), gz = (float)v3.GetField("z").GetValue(got[0]);
                detail = "camX=" + gx.ToString("0.0") + " camY=" + gy.ToString("0.0") + " camZ=" + gz.ToString("0.0")
                    + " targetX=" + ((float)v3.GetField("x").GetValue(got[1])).ToString("0.0") + " targetY=" + ((float)v3.GetField("y").GetValue(got[1])).ToString("0.0") + " targetZ=" + ((float)v3.GetField("z").GetValue(got[1])).ToString("0.0");
                return Math.Abs(gx - Num(a, "x", 0f)) < 5 && Math.Abs(gz - Num(a, "z", 0f)) < 5;
            }
            case "quadrants": detail = Quadrants(world, (int)Num(a, "step", 32f)); return true;
            case "seam": detail = Seam(world, a); return true;
            case "wait":
                sWaitUntil = DateTime.Now.AddSeconds(Num(a, "s", 1f));
                return true;
            case "screenshot":
            {
                Form f = (Form)sForm;
                Rectangle b = f.Bounds;   // screen copy: the 3D panel is not drawn by DrawToBitmap; CAW must be visible
                using (Bitmap bmp = new Bitmap(b.Width, b.Height))
                {
                    using (Graphics g = Graphics.FromImage(bmp)) g.CopyFromScreen(b.Location, Point.Empty, b.Size);
                    bmp.Save(a["path"], ImageFormat.Png);
                }
                detail = "path=" + a["path"] + " size=" + b.Width + "x" + b.Height;
                return true;
            }
            case "close":
                Close();
                return true;
        }
        detail = "unknown op";
        return false;
    }

    static void Close()
    {
        SetF(sForm, "mbPromptSaveWorld", false);   // no "save changes?" prompt on the way out
        SetF(sForm, "mbRunning", false);
    }

    // What File > New World does after its dialog returns OK, without the dialog (so without its size list).
    static bool NewWorld(string image, float heightScale, out string detail)
    {
        Type utils = sCaw.GetType("WorldBuilderCS.WorldBuilderUtils", true);
        Type worldT = sCaw.GetType("Sims3.CSHost.World", true);
        string[] layers;
        Array types;
        float gridScale;
        using (Form dlg = (Form)Activator.CreateInstance(sCaw.GetType("WorldBuilderCS.NewWorldDialog", true), new object[] { Call(sForm, "GetWorldFilesPath"), sForm }))
        {
            layers = (string[])GetP(dlg, "DefaultLayers");
            types = (Array)GetP(dlg, "LayerTerrainTypes");
            gridScale = (float)GetP(dlg, "GridScale");
        }
        string texDir = (string)GetP(sForm, "TerrainTexturesPath");
        SetF(sForm, "mbPromptSaveWorld", false);
        Call(sForm, "ShutdownCurrentlyLoadedWorld", false);
        Call(sForm, "EnableUI", false, true);
        bool ok = false;
        int added = 0;
        try
        {
            object world = Activator.CreateInstance(worldT);
            SetF(sForm, "mWorld", world);
            for (int i = 0; i < layers.Length; i++)
            {
                string tex = Path.Combine(texDir, layers[i]) + ".dds";
                object[] conv = new object[] { tex, null };
                if (!(bool)Method(utils, "ConvertImageToDDS", 2).Invoke(null, conv))
                {
                    if (i == 0) break;
                    continue;
                }
                if (i == 0)
                {
                    ok = (bool)Call(world, "InitFromImage", image, heightScale, gridScale, tex, types.GetValue(0), conv[1]);
                    if (!ok) break;
                }
                else Call(Call(world, "GetTerrain"), "AddPaintingLayer", conv[1], tex, types.GetValue(i), Path.GetFileName(tex), null);
                added++;
            }
            if (ok)
            {
                Call(sForm, "ExportAllWorldTextures");
                Call(GetF(sForm, "mWorldLayersControl"), "Init", sForm);
                Call(sForm, "InitializeScene");
                Call(sForm, "ActivateDefaultTool");
                Call(sForm, "ActivateSwarmRenderer");
            }
            else
            {
                ((IDisposable)world).Dispose();
                SetF(sForm, "mWorld", null);
            }
        }
        finally
        {
            Call(sForm, "EnableUI", true, true);
            Call(sForm, "UpdateMenus");
        }
        detail = ok ? "layers=" + added + " " + Info() : "InitFromImage failed (texture dir " + texDir + ")";
        return ok;
    }

    // Save (As) without the file dialog and without the result message boxes; the save log is returned instead.
    static bool Save(object world, string path, out string detail)
    {
        if (world == null) { detail = "no world"; return false; }
        string cur = (string)Call(world, "GetSaveFilePath");
        if (string.IsNullOrEmpty(path)) path = cur;
        if (string.IsNullOrEmpty(path)) { detail = "no save path"; return false; }
        bool saveAs = string.Compare(path, cur, true) != 0;
        object layers = GetF(sForm, "mWorldLayersControl");
        if (layers != null) Call(layers, "AutoClusterTrees");
        if (saveAs) Call(sForm, "ShutdownRCS");
        bool ok = (bool)Call(world, "Save", path, "kLittle");
        if (ok || !saveAs) Call(sForm, "SaveWorldSettings", path);
        int status = (int)Call(world, "GetLoadSaveLogErrorStatus");
        string saveLog = (string)Call(world, "GetLoadSaveLog");
        if (saveAs) Call(sForm, "InitRCS");
        if (ok && layers != null) Call(layers, "SetWorldNodeName");
        detail = "path=" + path + " status=" + status + " log=" + (saveLog ?? "").Trim();
        return ok && status != 3;   // 3 = failed, 2 = saved with warnings (CAW's own result switch)
    }

    static bool PlaceLot(object world, Dictionary<string, string> a, out string detail)
    {
        float x = Num(a, "x", 0f), z = Num(a, "z", 0f);
        MethodInfo create = Method(world.GetType(), "CreateNewLot", 1);
        object desc = Activator.CreateInstance(create.GetParameters()[0].ParameterType.GetElementType());
        Type dt = desc.GetType();
        dt.GetField("mWidth").SetValue(desc, (uint)Num(a, "w", 20f));
        dt.GetField("mHeight").SetValue(desc, (uint)Num(a, "h", 30f));
        dt.GetField("mRotation").SetValue(desc, Num(a, "rot", 0f));
        FieldInfo lt = dt.GetField("mLotType");
        lt.SetValue(desc, Enum.Parse(lt.FieldType, a.ContainsKey("type") ? a["type"] : "Residential", true));
        FieldInfo pf = dt.GetField("mPosition");
        object pos = Activator.CreateInstance(pf.FieldType);
        pf.FieldType.GetField("x").SetValue(pos, x);
        pf.FieldType.GetField("y").SetValue(pos, (float)Call(world, "GetTerrainHeight", x, z));
        pf.FieldType.GetField("z").SetValue(pos, z);
        pf.SetValue(desc, pos);
        object lot = create.Invoke(world, new object[] { desc });
        if (lot == null) { detail = "CreateNewLot returned null at " + x + "," + z; return false; }
        if (!(bool)Call(sForm, "AddLot", lot))
        {
            Call(world, "DeleteNewLot", lot);
            detail = "AddLot refused";
            return false;
        }
        detail = "id=0x" + Convert.ToUInt64(GetP(lot, "Id")).ToString("X") + " x=" + x + " z=" + z + " lots=" + ((ICollection)Call(sForm, "GetAllLots")).Count;
        return true;
    }

    static object V3(Type t, float x, float y, float z)
    {
        object v = Activator.CreateInstance(t);
        t.GetField("x").SetValue(v, x);
        t.GetField("y").SetValue(v, y);
        t.GetField("z").SetValue(v, z);
        return v;
    }

    static float SeaLevel(object world) { object sea = Call(world, "GetSea"); return sea == null ? float.NaN : (float)Call(sea, "GetSeaLevel"); }

    // Terrain heights sampled per world quadrant (q1 = low x, low z; q2 = high x, low z; q3 = low x, high z; q4 = high x, high z):
    // share of samples below the sea level, lowest, mean and highest height.
    static string Quadrants(object world, int step)
    {
        object c = Call(world, "GetCenter");
        float cx = (float)c.GetType().GetField("x").GetValue(c), cz = (float)c.GetType().GetField("z").GetValue(c), sea = SeaLevel(world);
        MethodInfo h = Method(world.GetType(), "GetTerrainHeight", 2);
        StringBuilder sb = new StringBuilder("seaLevel=" + sea + " step=" + step);
        for (int q = 0; q < 4; q++)
        {
            float x0 = (q % 2) * cx, z0 = (q / 2) * cz, min = float.MaxValue, max = float.MinValue;
            double sum = 0;
            int n = 0, under = 0;
            for (float z = z0 + step / 2f; z < z0 + cz; z += step)
                for (float x = x0 + step / 2f; x < x0 + cx; x += step)
                {
                    float v = (float)h.Invoke(world, new object[] { x, z });
                    n++; sum += v;
                    if (v < sea) under++;
                    if (v < min) min = v;
                    if (v > max) max = v;
                }
            sb.Append(" q" + (q + 1) + "under=" + (100.0 * under / n).ToString("0.0") + " q" + (q + 1) + "min=" + min.ToString("0.0") + " q" + (q + 1) + "mean=" + (sum / n).ToString("0.0") + " q" + (q + 1) + "max=" + max.ToString("0.0"));
        }
        return sb.ToString();
    }

    // Height step across a seam line: axis=z at=2048 from=0 to=2048 compares (x, at - d) with (x, at + d) for x in from..to.
    static string Seam(object world, Dictionary<string, string> a)
    {
        bool alongX = a["axis"] == "z";   // the seam is the line z = at, walked along x
        float at = Num(a, "at", 2048f), from = Num(a, "from", 0f), to = Num(a, "to", 2048f), d = Num(a, "d", 16f), sea = SeaLevel(world);
        MethodInfo h = Method(world.GetType(), "GetTerrainHeight", 2);
        float maxStep = 0, min = float.MaxValue, max = float.MinValue, maxAt = 0;
        double sum = 0;
        int n = 0, under = 0;
        for (float t = from + 4; t < to; t += 8)
        {
            float lo = (float)h.Invoke(world, alongX ? new object[] { t, at - d } : new object[] { at - d, t });
            float hi = (float)h.Invoke(world, alongX ? new object[] { t, at + d } : new object[] { at + d, t });
            float mid = (float)h.Invoke(world, alongX ? new object[] { t, at } : new object[] { at, t });
            float s = Math.Abs(hi - lo);
            n++; sum += s;
            if (s > maxStep) { maxStep = s; maxAt = t; }
            if (mid < sea) under++;
            if (mid < min) min = mid;
            if (mid > max) max = mid;
        }
        return "axis=" + a["axis"] + " at=" + at + " d=" + d + " maxStep=" + maxStep.ToString("0.0") + " maxStepAt=" + maxAt + " meanStep=" + (sum / n).ToString("0.00")
            + " minH=" + min.ToString("0.0") + " maxH=" + max.ToString("0.0") + " under=" + (100.0 * under / n).ToString("0.0");
    }

    static string Info()
    {
        object world = GetF(sForm, "mWorld");
        if (world == null) return "world=none";
        object c = Call(world, "GetCenter");
        float cx = (float)c.GetType().GetField("x").GetValue(c), cz = (float)c.GetType().GetField("z").GetValue(c);
        // centre x 2 = world size in metres (inferred from the name; the first live run checks it against the PNG size)
        return "sizeX=" + (cx * 2) + " sizeZ=" + (cz * 2) + " seaLevel=" + SeaLevel(world) + " centerH=" + Call(world, "GetTerrainHeight", cx, cz)
            + " lots=" + ((ICollection)Call(sForm, "GetAllLots")).Count + " modified=" + Call(world, "IsModified")
            + " file=" + Call(world, "GetSaveFilePath");
    }

    // ---- reflection helpers ----

    static MethodInfo Method(Type t, string name, int nargs)
    {
        for (Type c = t; c != null; c = c.BaseType)
            foreach (MethodInfo m in c.GetMethods(BF | BindingFlags.DeclaredOnly))
                if (m.Name == name && m.GetParameters().Length == nargs) return m;
        throw new MissingMethodException(t.FullName, name + "/" + nargs);
    }

    // Calls by name and argument count; string arguments are converted to the parameter type (numbers, bools, enums).
    static object Call(object target, string name, params object[] args)
    {
        MethodInfo m = Method(target.GetType(), name, args.Length);
        ParameterInfo[] ps = m.GetParameters();
        for (int i = 0; i < args.Length; i++)
        {
            Type pt = ps[i].ParameterType;
            if (pt.IsByRef) pt = pt.GetElementType();
            if (args[i] is string && pt != typeof(string) && pt != typeof(object))
                args[i] = pt.IsEnum ? Enum.Parse(pt, (string)args[i], true) : Convert.ChangeType(args[i], pt, System.Globalization.CultureInfo.InvariantCulture);
        }
        return m.Invoke(m.IsStatic ? null : target, args);
    }

    static FieldInfo Field(object o, string name)
    {
        for (Type c = o.GetType(); c != null; c = c.BaseType)
        {
            FieldInfo f = c.GetField(name, BF | BindingFlags.DeclaredOnly);
            if (f != null) return f;
        }
        throw new MissingFieldException(o.GetType().FullName, name);
    }

    // tree nodes of the World Layers panel whose object is a layer
    static void LayerNodes(object node, List<object> found)
    {
        object tag = GetP(node, "Tag");
        if (tag != null && tag.GetType().Name == "Layer") found.Add(node);
        object kids = GetP(node, "Nodes");
        for (int i = 0, n = (int)GetP(kids, "Count"); i < n; i++) LayerNodes(Item(kids, i), found);
    }

    static object Item(object list, int i) { return list.GetType().GetProperty("Item", new Type[] { typeof(int) }).GetValue(list, new object[] { i }); }
    static object GetF(object o, string name) { return Field(o, name).GetValue(o); }
    static void SetF(object o, string name, object v) { Field(o, name).SetValue(o, v); }
    static object GetP(object o, string name) { return o.GetType().GetProperty(name, BF).GetValue(o, null); }
    static float Num(Dictionary<string, string> a, string k, float d) { return a.ContainsKey(k) ? float.Parse(a[k], System.Globalization.CultureInfo.InvariantCulture) : d; }
    static string Short(object e) { string s = e == null ? "" : e.ToString(); return s.Length > 3000 ? s.Substring(0, 3000) : s; }

    // ---- log ----

    static void Log(string kind, string what, params object[] kv)
    {
        StringBuilder sb = new StringBuilder();
        sb.Append(DateTime.Now.ToString("yyyy-MM-ddTHH:mm:ss.fff")).Append(' ').Append(kind).Append(' ').Append(what);
        for (int i = 0; i + 1 < kv.Length; i += 2)
        {
            string v = Convert.ToString(kv[i + 1], System.Globalization.CultureInfo.InvariantCulture) ?? "";
            sb.Append(' ').Append(kv[i]).Append('=');
            if (v.Length > 0 && v.IndexOfAny(new char[] { ' ', '"', '\n', '\r', '\t', '\\' }) < 0) sb.Append(v);
            else sb.Append('"').Append(v.Replace("\\", "\\\\").Replace("\"", "\\\"").Replace("\r", "").Replace("\n", "\\n").Replace("\t", " ")).Append('"');
        }
        lock (sLogLock) sLog.WriteLine(sb.ToString());
    }

    // ---- watchdog thread: memory, dialogs, step timeout ----

    static void Watchdog()
    {
        Dictionary<IntPtr, bool> seen = new Dictionary<IntPtr, bool>();
        Process me = Process.GetCurrentProcess();
        bool hangLogged = false;
        for (int tick = 0; ; tick++)
        {
            Thread.Sleep(1000);
            try
            {
                if (sTimer == null)
                {
                    // The step timer is made on the UI thread once CAW's main form exists: a window made before CAW's Main
                    // breaks its SetCompatibleTextRenderingDefault call. CAW's loop calls Application.DoEvents, which delivers the ticks.
                    Form f = sFormT.GetProperty("Instance", BF).GetValue(null, null) as Form;
                    if (f != null && f.IsHandleCreated)
                        f.BeginInvoke((MethodInvoker)delegate
                        {
                            if (sTimer != null) return;
                            sTimer = new System.Windows.Forms.Timer();
                            sTimer.Interval = 250;
                            sTimer.Tick += Tick;
                            sTimer.Start();
                        });
                }
                if (tick % 2 == 0)
                {
                    me.Refresh();
                    Log("mem", "sample", "privMB", me.PrivateMemorySize64 >> 20, "virtMB", me.VirtualMemorySize64 >> 20,
                        "peakVirtMB", me.PeakVirtualMemorySize64 >> 20, "wsMB", me.WorkingSet64 >> 20, "step", sBusy ? (int)sStepNo : 0);
                }
                List<IntPtr> found = new List<IntPtr>();
                EnumThreadWindows(sUiThread, delegate(IntPtr h, IntPtr l)
                {
                    if (IsWindowVisible(h) && h != sMain && ClassOf(h) == "#32770") found.Add(h);
                    return true;
                }, IntPtr.Zero);
                if (sMain != IntPtr.Zero && !IsWindowEnabled(sMain))
                {
                    IntPtr pop = GetWindow(sMain, 6);   // GW_ENABLEDPOPUP: the modal window that disabled the main form
                    if (pop != IntPtr.Zero && pop != sMain && IsWindowVisible(pop) && !found.Contains(pop)) found.Add(pop);
                }
                foreach (IntPtr h in found)
                {
                    if (seen.ContainsKey(h)) continue;
                    seen[h] = true;
                    string title = TextOf(h);
                    StringBuilder text = new StringBuilder();
                    EnumChildWindows(h, delegate(IntPtr c, IntPtr l)
                    {
                        string t = TextOf(c);
                        if (t.Length > 0 && text.Length < 2000) text.Append(t).Append(" | ");
                        return true;
                    }, IntPtr.Zero);
                    bool close = sDismiss != null && sDismiss.IsMatch(title + "\n" + text);
                    Log("dialog", "open", "class", ClassOf(h), "title", title, "text", text.ToString(), "action", close ? "closed" : "none", "step", sBusy ? (int)sStepNo : 0);
                    if (close) PostMessage(h, 0x0010 /* WM_CLOSE */, IntPtr.Zero, IntPtr.Zero);
                }
                if (sBusy && !hangLogged && sStepTimeoutS > 0 && (DateTime.Now - sStepStart).TotalSeconds > sStepTimeoutS)
                {
                    hangLogged = true;
                    string dump = Path.Combine(Path.GetDirectoryName(Path.GetFullPath(((FileStream)sLog.BaseStream).Name)), "hang-step" + sStepNo + ".dmp");
                    bool wrote = false;
                    using (FileStream fs = new FileStream(dump, FileMode.Create, FileAccess.ReadWrite))
                        wrote = MiniDumpWriteDump(me.Handle, (uint)me.Id, fs.SafeFileHandle.DangerousGetHandle(), 0x1000 /* WithThreadInfo */, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero);
                    Log("hang", "step", "n", sStepNo, "afterS", sStepTimeoutS, "dump", wrote ? dump : "", "dumpOk", wrote ? 1 : 0);
                }
            }
            catch (Exception e)
            {
                Log("exception", "watchdog", "text", Short(e));
            }
        }
    }

    static string ClassOf(IntPtr h)
    {
        StringBuilder sb = new StringBuilder(128);
        GetClassName(h, sb, sb.Capacity);
        return sb.ToString();
    }

    // WM_GETTEXT with a timeout: the UI thread may be busy in a long step
    static string TextOf(IntPtr h)
    {
        StringBuilder sb = new StringBuilder(1024);
        IntPtr res;
        SendMessageTimeout(h, 0x000D, (IntPtr)sb.Capacity, sb, 0x0002 /* SMTO_ABORTIFHUNG */, 500, out res);
        return sb.ToString().Trim();
    }

    // ---- game folder override (this process only; no registry or file change) ----
    // The engine (Sims3Common.dll) reads the game folder from HKLM "Install Dir" (32-bit view) with RegQueryValueExW and has no
    // other source. When that value names a folder that is gone (game moved to another Steam library), CAW starts with
    // "The Sims 3 game data was not found". With ATLAS_CAW_GAME_DIR the host points the DLL's import slot for RegQueryValueExW at
    // RegHook, which hands back the given folder whenever the answer would be the stale one. docs/009 §6.
    [UnmanagedFunctionPointer(CallingConvention.StdCall, CharSet = CharSet.Unicode)]
    delegate int RegQueryDelegate(IntPtr key, string name, IntPtr reserved, IntPtr type, IntPtr data, IntPtr size);

    static void HookInstallDir(string dir)
    {
        using (Microsoft.Win32.RegistryKey k = Microsoft.Win32.Registry.LocalMachine.OpenSubKey("SOFTWARE\\Sims\\The Sims 3"))
            sStaleDir = k == null ? null : k.GetValue("Install Dir") as string;
        if (!sGameDir.EndsWith("\\")) sGameDir += "\\";
        if (sStaleDir != null && Directory.Exists(Path.Combine(sStaleDir, "GameData"))) sStaleDir = null;   // registry folder is fine: only ExePath may need help
        IntPtr mod = LoadLibrary(Path.Combine(dir, "Sims3Common.dll"));
        if (mod == IntPtr.Zero) { Log("gamedir", "nohook", "why", "LoadLibrary Sims3Common.dll failed " + Marshal.GetLastWin32Error()); return; }
        long b = mod.ToInt64();
        int nt = Marshal.ReadInt32(mod, 0x3C), imp = Marshal.ReadInt32(mod, nt + 0x80);   // PE32 import directory RVA
        int slots = 0;
        for (int d = imp; Marshal.ReadInt32(mod, d + 12) != 0; d += 20)
        {
            if (!Marshal.PtrToStringAnsi((IntPtr)(b + Marshal.ReadInt32(mod, d + 12))).Equals("ADVAPI32.dll", StringComparison.OrdinalIgnoreCase)) continue;
            int names = Marshal.ReadInt32(mod, d), iat = Marshal.ReadInt32(mod, d + 16);
            for (int i = 0; ; i++)
            {
                int n = Marshal.ReadInt32(mod, names + i * 4);
                if (n == 0) break;
                if (n < 0 || Marshal.PtrToStringAnsi((IntPtr)(b + n + 2)) != "RegQueryValueExW") continue;
                IntPtr slot = (IntPtr)(b + iat + i * 4);
                uint old;
                sRegHook = RegHook;
                VirtualProtect(slot, (UIntPtr)4, 0x04 /* PAGE_READWRITE */, out old);
                Marshal.WriteIntPtr(slot, Marshal.GetFunctionPointerForDelegate(sRegHook));
                VirtualProtect(slot, (UIntPtr)4, old, out old);
                slots++;
            }
        }
        Log("gamedir", slots > 0 ? "hook" : "nohook", "staleRegistry", sStaleDir ?? "", "gameDir", sGameDir, "slots", slots);
    }

    static int RegHook(IntPtr key, string name, IntPtr reserved, IntPtr type, IntPtr data, IntPtr size)
    {
        if (name != "Install Dir" || size == IntPtr.Zero)
        {
            int rr = RegQueryValueExW(key, name, reserved, type, data, size);
            // Steam registrations have no "ExePath" value; without it CAW's version check reads no game Default.ini and
            // reports "not compatible with Create-a-World". Answer with the game exe of the given folder.
            if (name == "ExePath" && rr == 2 /* ERROR_FILE_NOT_FOUND */ && size != IntPtr.Zero)
            {
                rr = Answer(sGameDir + "Game\\Bin\\TS3.exe", type, data, size);
                if (rr == 0 && data != IntPtr.Zero && Interlocked.Increment(ref sExeHits) == 1) Log("gamedir", "exepath", "value", sGameDir + "Game\\Bin\\TS3.exe");
                return rr;
            }
            // the first registry reads of the engine, for start-up triage (which values it asks for and what it gets)
            if (Interlocked.Increment(ref sRegSeen) <= 40)
                Log("reg", "read", "name", name ?? "", "ret", rr, "value", rr == 0 && data != IntPtr.Zero && type != IntPtr.Zero && Marshal.ReadInt32(type) == 1 ? Marshal.PtrToStringUni(data) : rr == 0 && data != IntPtr.Zero && type == IntPtr.Zero ? Marshal.PtrToStringUni(data, Math.Min(Marshal.ReadInt32(size) / 2, 120)).TrimEnd('\0') : "");
            return rr;
        }
        // read the real value into our own buffer first: only the stale game folder is replaced, other products keep theirs
        int cb = 2048, t;
        IntPtr buf = Marshal.AllocHGlobal(cb);
        try
        {
            int r = RegQueryValueExW(key, name, reserved, out t, buf, ref cb);
            if (Interlocked.Increment(ref sRegSeen) <= 40) Log("reg", "read", "name", name, "ret", r, "value", r == 0 && t == 1 ? Marshal.PtrToStringUni(buf) : "");
            if (r != 0 || t != 1 /* REG_SZ */ || sStaleDir == null || !string.Equals(Marshal.PtrToStringUni(buf).TrimEnd('\0'), sStaleDir, StringComparison.OrdinalIgnoreCase))
                return RegQueryValueExW(key, name, reserved, type, data, size);
            int ans = Answer(sGameDir, type, data, size);
            if (ans != 0 || data == IntPtr.Zero) return ans;
            if (Interlocked.Increment(ref sRegHits) == 1) Log("gamedir", "hit", "override", sGameDir);
            return 0;
        }
        finally { Marshal.FreeHGlobal(buf); }
    }

    // a REG_SZ answer with the usual size protocol (size query, ERROR_MORE_DATA)
    static int Answer(string value, IntPtr type, IntPtr data, IntPtr size)
    {
        byte[] bytes = Encoding.Unicode.GetBytes(value + "\0");
        int room = Marshal.ReadInt32(size);
        Marshal.WriteInt32(size, bytes.Length);
        if (type != IntPtr.Zero) Marshal.WriteInt32(type, 1);
        if (data == IntPtr.Zero) return 0;
        if (room < bytes.Length) return 234;
        Marshal.Copy(bytes, 0, data, bytes.Length);
        return 0;
    }

    [DllImport("advapi32.dll", CharSet = CharSet.Unicode)] static extern int RegQueryValueExW(IntPtr key, string name, IntPtr reserved, IntPtr type, IntPtr data, IntPtr size);
    [DllImport("advapi32.dll", CharSet = CharSet.Unicode)] static extern int RegQueryValueExW(IntPtr key, string name, IntPtr reserved, out int type, IntPtr data, ref int size);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr LoadLibrary(string path);
    [DllImport("kernel32.dll")] static extern bool VirtualProtect(IntPtr addr, UIntPtr size, uint prot, out uint old);

    // ---- crash capture: first-chance access violations ----
    // CLR 2 turns a native access violation into an exception that CAW's Main catches and shows as "has crashed" with the
    // message only. This handler runs first, on the faulting thread, and logs where it happened (module + offset, the
    // address touched, the managed frames above it) and writes one minidump. It never handles the exception.
    delegate int VehDelegate(IntPtr exceptionPointers);
    static VehDelegate sVeh;
    static int sAvCount;

    static int OnNativeException(IntPtr ep)
    {
        try
        {
            IntPtr rec = Marshal.ReadIntPtr(ep);
            uint code = (uint)Marshal.ReadInt32(rec);
            if (code != 0xC0000005 || Interlocked.Increment(ref sAvCount) > 3) return 0;   // EXCEPTION_CONTINUE_SEARCH
            long addr = (uint)Marshal.ReadInt32(rec, 12), target = (uint)Marshal.ReadInt32(rec, 24);
            int rw = Marshal.ReadInt32(rec, 20);
            string where = "?";
            foreach (ProcessModule m in Process.GetCurrentProcess().Modules)
            {
                long b = (uint)m.BaseAddress.ToInt32();
                if (addr >= b && addr < b + m.ModuleMemorySize) { where = m.ModuleName + "+0x" + (addr - b).ToString("X"); break; }
            }
            string dump = "";
            if (sAvCount == 1)
            {
                dump = Path.Combine(Path.GetDirectoryName(Path.GetFullPath(((FileStream)sLog.BaseStream).Name)), "crash-av1.dmp");
                int[] info = new int[] { (int)GetCurrentThreadId(), ep.ToInt32(), 0 };   // MINIDUMP_EXCEPTION_INFORMATION
                GCHandle pin = GCHandle.Alloc(info, GCHandleType.Pinned);
                Process me = Process.GetCurrentProcess();
                using (FileStream fs = new FileStream(dump, FileMode.Create, FileAccess.ReadWrite))
                    if (!MiniDumpWriteDump(me.Handle, (uint)me.Id, fs.SafeFileHandle.DangerousGetHandle(), 0x1000, pin.AddrOfPinnedObject(), IntPtr.Zero, IntPtr.Zero)) dump = "";
                pin.Free();
            }
            Log("crash", "av", "n", sAvCount, "at", "0x" + addr.ToString("X8"), "module", where, "access", rw == 0 ? "read" : rw == 1 ? "write" : "execute",
                "target", "0x" + target.ToString("X8"), "thread", GetCurrentThreadId(), "ui", GetCurrentThreadId() == sUiThread ? 1 : 0, "step", sBusy ? (int)sStepNo : 0,
                "dump", dump, "stack", Short(Environment.StackTrace));
        }
        catch { }
        return 0;
    }

    [DllImport("kernel32.dll")] static extern IntPtr AddVectoredExceptionHandler(uint first, VehDelegate handler);

    delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();
    [DllImport("user32.dll")] static extern bool EnumThreadWindows(uint thread, EnumProc cb, IntPtr l);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr parent, EnumProc cb, IntPtr l);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] static extern bool IsWindowEnabled(IntPtr h);
    [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr h, uint cmd);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder sb, int max);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr h, uint msg, IntPtr w, StringBuilder l, uint flags, uint ms, out IntPtr res);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
    [DllImport("dbghelp.dll", SetLastError = true)] static extern bool MiniDumpWriteDump(IntPtr process, uint pid, IntPtr file, uint type, IntPtr ex, IntPtr user, IntPtr cb);
}
