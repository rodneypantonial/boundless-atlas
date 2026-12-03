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
    static Thread sUiManaged;
    static DateTime sCloseAt = DateTime.MinValue;   // when the close step told CAW to stop its loop
    static int sCloseTimeoutS = 60;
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
            sUiManaged = Thread.CurrentThread;
            int ct;
            if (int.TryParse(System.Environment.GetEnvironmentVariable("ATLAS_CAW_CLOSE_TIMEOUT_S"), out ct) && ct > 0) sCloseTimeoutS = ct;
            sVeh = OnNativeException;
            AddVectoredExceptionHandler(1, sVeh);
            if (sGameDir != null) HookInstallDir(dir);
            HookD3D(dir);
            LoadB7();
            string testPipe = System.Environment.GetEnvironmentVariable("ATLAS_CAW_TEST_PIPE");
            if (!string.IsNullOrEmpty(testPipe)) StartTestPipe(testPipe);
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
            Log("host", "pipes", "names", EnginePipes());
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
        MemSample();
        string detail = "";
        bool ok;
        try { ok = RunStep(op, a, out detail); }
        catch (Exception ex) { ok = false; detail = Short(ex is TargetInvocationException && ex.InnerException != null ? ex.InnerException : ex); }
        MemSample();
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
            case "road": return Road(world, a, out detail);
            case "junction": return JunctionAt(world, a, out detail);
            case "routing":
            {
                // never above 4096 m: CAW's routing writers keep 14 bits of the portal chunk (16,384 chunks = 4096 m), so a
                // larger world would be built with wrapped chunks (docs/047 §1.4, H-3). force=1 only for a test of that.
                float side = WorldSide(world);
                if (side > 4096f && !a.ContainsKey("force")) { detail = "refused: world " + side + " m is over 4096 m, CAW routing would wrap the 14-bit portal chunk (docs/047 §1.4)"; return false; }
                // Tools > Rebuild Routing Data (what the menu item does); a save also runs it when routing is marked dirty
                Call(world, "RebuildRoutingData");
                detail = "rebuilt=1 dirtyAfter=" + ((bool)Call(world, "RoutingDataNeedsRebuild") ? 1 : 0);
                return true;
            }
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
                // name=<text>: what a label edit of the node does (RenameObjMgr; a layer is an object manager)
                if (a.ContainsKey("name") && !(bool)Call(ctl, "RenameObjMgr", added, a["name"])) { detail = "rename to " + a["name"] + " refused"; return false; }
                detail = "layerNodes=" + after.Count + " active=" + GetP(added, "Text");
                return GetF(ctl, "mActiveLayer") == added && (!a.ContainsKey("name") || (string)GetP(added, "Text") == a["name"]);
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
            case "undo": return Undo(world, a, out detail);
            case "packages":
                // the engine's resource registration for a folder of .package files (CSHostWrap SharedInitialization), so
                // CAW's object creator finds our far stand-ins (docs/041) by key [inferred: not run yet, docs/047 CW-2]
                Method(FindType("Sims3.CSHost.SharedInitialization"), "RegisterResourcePackages", 1).Invoke(null, new object[] { a["dir"] });
                detail = "registered=" + a["dir"];
                return true;
            case "standin": return StandIn(a, out detail);
            case "standin-clear":
            {
                // the World Layers panel's delete of one layer by name (a layer node's tag is an object manager)
                object ctl = GetF(sForm, "mWorldLayersControl");
                object node = Call(ctl, "GetLayerNodeByName", a["layer"]);
                if (node == null) { detail = "removed=0 absent=1"; return true; }
                Call(ctl, "DeleteNodeTag", node, false);
                bool gone = Call(ctl, "GetLayerNodeByName", a["layer"]) == null;
                detail = "removed=" + (gone ? 1 : 0) + " absent=0";
                return gone;
            }
            case "quadrants": detail = Quadrants(world, (int)Num(a, "step", 32f)); return true;
            case "seam": detail = Seam(world, a); return true;
            case "wait":
                sWaitUntil = DateTime.Now.AddSeconds(Num(a, "s", 1f));
                return true;
            case "screenshot": return Screenshot(a, out detail);
            case "close":
                // testHang=1 (harness test only): start the close clock but leave CAW running, to exercise the close-hang path
                if (a.ContainsKey("testHang")) sCloseAt = DateTime.Now; else Close();
                return true;
        }
        detail = "unknown op";
        return false;
    }

    // Pictures come from the 3D viewport's own render target (the Direct3D back buffer, read through the device the engine
    // created), so they do not depend on what is on the screen: CAW may be covered or on another desktop, and nothing on the
    // user's screen moves. Tried and dropped (2026-11-26): PrintWindow and BitBlt of the window or the panel give the 3D
    // panel as one flat colour once CAW is covered, and a plain screen copy once produced six pictures of a browser.
    // method=screen is the old way, kept for a picture with CAW's panels around the viewport: it lifts the window above the
    // others for the copy without taking the focus and fails when CAW is still not what the screen shows.
    static bool Screenshot(Dictionary<string, string> a, out string detail)
    {
        string method = a.ContainsKey("method") ? a["method"] : "target";
        if (method == "target")
        {
            string why = SaveBackBuffer(a["path"]);
            detail = "path=" + a["path"] + " method=target " + why;
            return why.StartsWith("size=");
        }
        Form f = (Form)sForm;
        Rectangle b = f.Bounds;
        bool top;
        SetWindowPos(f.Handle, (IntPtr)(-1) /* HWND_TOPMOST */, 0, 0, 0, 0, 0x13 /* NOSIZE | NOMOVE | NOACTIVATE */);
        try
        {
            Thread.Sleep(300);
            POINT c; c.x = b.Left + b.Width * 2 / 3; c.y = b.Top + b.Height / 2;
            top = GetAncestor(WindowFromPoint(c), 2 /* GA_ROOT */) == f.Handle;
            using (Bitmap bmp = new Bitmap(b.Width, b.Height))
            {
                using (Graphics g = Graphics.FromImage(bmp)) g.CopyFromScreen(b.Location, Point.Empty, b.Size);
                bmp.Save(a["path"], ImageFormat.Png);
            }
        }
        finally { SetWindowPos(f.Handle, (IntPtr)(-2) /* HWND_NOTOPMOST */, 0, 0, 0, 0, 0x13); }
        detail = "path=" + a["path"] + " method=screen size=" + b.Width + "x" + b.Height + " onTop=" + (top ? 1 : 0);
        return top;
    }

    static void Close()
    {
        SetF(sForm, "mbPromptSaveWorld", false);   // no "save changes?" prompt on the way out
        SetF(sForm, "mbRunning", false);
        sCloseAt = DateTime.Now;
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
        // skipRefused=1 (lot tables): a place CAW refuses (overlap, edge, slope) is logged and skipped, not a failed step
        bool skip = a.ContainsKey("skipRefused");
        if (lot == null) { detail = (skip ? "skipped=1 " : "") + "CreateNewLot returned null at " + x + "," + z; return skip; }
        if (!(bool)Call(sForm, "AddLot", lot))
        {
            Call(world, "DeleteNewLot", lot);
            detail = (skip ? "skipped=1 " : "") + "AddLot refused at " + x + "," + z;
            return skip;
        }
        // flatten=<metres>: the lot panel's Flatten Lot (CmdFlattenLot through the undo stack, as the button does)
        string flat = "";
        if (a.ContainsKey("flatten"))
        {
            object cmd = Activator.CreateInstance(sCaw.GetType("WorldBuilderCS.CmdFlattenLot", true), BF, null, new object[] { lot, world, Num(a, "flatten", 0f), false }, null); // internal ctor
            if (!(bool)Call(sForm, "SubmitUndoCommand", cmd)) { detail = "flatten refused at " + x + "," + z; return false; }
            flat = " flat=" + Num(a, "flatten", 0f) + " h=" + (float)Call(world, "GetTerrainHeight", x + 1f, z + 1f);
        }
        detail = "id=0x" + Convert.ToUInt64(GetP(lot, "Id")).ToString("X") + " x=" + x + " z=" + z + flat + " lots=" + ((ICollection)Call(sForm, "GetAllLots")).Count;
        return true;
    }

    // docs/032: the CAW patch DLL (native/caw-b7, built as winmm.dll) loaded by full path once the engine DLL is in, so its
    // DllMain patches this process as the proxy does in a player's CAW folder. caw-copy stays stock. Its own log names each patch.
    static void LoadB7()
    {
        string p = System.Environment.GetEnvironmentVariable("ATLAS_CAW_B7_DLL");
        if (string.IsNullOrEmpty(p)) return;
        DateTime t = DateTime.Now;
        IntPtr h = LoadLibrary(p);
        int err = h == IntPtr.Zero ? Marshal.GetLastWin32Error() : 0;
        // the DLL's DllMain does nothing; AtlasCawInit reads its ini, logs its start line and installs (harness path, docs/032)
        IntPtr init = h == IntPtr.Zero ? IntPtr.Zero : GetProcAddress(h, "AtlasCawInit");
        if (init != IntPtr.Zero) ((B7Init)Marshal.GetDelegateForFunctionPointer(init, typeof(B7Init)))();
        Log("b7", h == IntPtr.Zero || init == IntPtr.Zero ? "fail" : "load", "path", p, "ms", (long)(DateTime.Now - t).TotalMilliseconds, "error", err, "init", init == IntPtr.Zero ? 0 : 1);
    }
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate void B7Init();

    // Road splines and junctions in the world, summed over the road texture sets (what the road panel lists).
    static string RoadCounts(object world)
    {
        object terrain = Call(world, "GetTerrain");
        if (terrain == null) return "roads=0 junctions=0";
        int n = (int)Convert.ToUInt32(Call(terrain, "GetRoadTextureArraySize")), splines = 0, junctions = 0;
        for (int i = 0; i < n; i++)
        {
            ICollection s = (ICollection)Call(terrain, "GetRoadTextureSetRoadSplines", (ushort)i), j = (ICollection)Call(terrain, "GetRoadTextureSetRoadIntersections", (ushort)i);
            if (s != null) splines += s.Count;
            if (j != null) junctions += j.Count;
        }
        return "roads=" + splines + " junctions=" + junctions;
    }

    // A road along a path, the way CAW's New Road tool lays one (NewRoadTool.MouseDown) but without the mouse: one
    // CmdCreateRoadSpline per piece through the form's undo stack, knots where the tool puts them (start, 40 % and 60 % of
    // the piece, end; a later piece starts at the previous end with a mirrored tangent), each piece's port 0 joined to the
    // previous piece's port 1 (CmdConnectRoadPorts). path = "x,z;x,z;..." in metres; legs longer than seg (default 32 m) are
    // split. junction = start|end|both puts a junction (CmdCreateRoadIntersection, rotation junctionRot radians, default the
    // road's heading) at that end first. Then both road ends snap to a free junction port in CAW's snap range as the tool
    // snaps its last piece (knot to the port, the next knot 15 m out along the port normal, ports joined): a gate at a seam
    // (docs/022 §3.3) is a road that ends in a junction on the seam line.
    static bool Road(object world, Dictionary<string, string> a, out string detail)
    {
        if (world == null) { detail = "no world"; return false; }
        if (!(bool)Call(world, "TryEdit")) { detail = "world not editable (TryEdit false)"; return false; }
        object terrain = Call(world, "GetTerrain");
        ConstructorInfo sc = sCaw.GetType("WorldBuilderCS.CmdCreateRoadSpline", true).GetConstructors()[0];
        Type v2 = sc.GetParameters()[2].ParameterType;
        List<float[]> pts = new List<float[]>();
        foreach (string p in a["path"].Split(';'))
        {
            string[] xz = p.Split(',');
            if (xz.Length != 2) { detail = "path: x,z;x,z;... expected, got " + p; return false; }
            pts.Add(new float[] { float.Parse(xz[0], System.Globalization.CultureInfo.InvariantCulture), float.Parse(xz[1], System.Globalization.CultureInfo.InvariantCulture) });
        }
        if (pts.Count < 2) { detail = "path: two points at least"; return false; }
        float seg = Num(a, "seg", 32f), len = 0;
        List<float[]> p2 = new List<float[]>();
        p2.Add(pts[0]);
        for (int i = 1; i < pts.Count; i++)
        {
            float dx = pts[i][0] - pts[i - 1][0], dz = pts[i][1] - pts[i - 1][1], l = (float)Math.Sqrt(dx * dx + dz * dz);
            int n = Math.Max(1, (int)Math.Ceiling(l / seg));
            for (int k = 1; k <= n; k++) p2.Add(new float[] { pts[i - 1][0] + dx * k / n, pts[i - 1][1] + dz * k / n });
            len += l;
        }
        bool sidewalk = a.ContainsKey("sidewalk") && a["sidewalk"] == "1";
        string junction = a.ContainsKey("junction") ? a["junction"] : "";
        int junctions = 0;
        if (junction == "start" || junction == "both") { if (!Junction(terrain, v2, p2[0], p2[1], a, sidewalk)) { detail = "junction at the start refused"; return false; } junctions++; }
        if (junction == "end" || junction == "both") { if (!Junction(terrain, v2, p2[p2.Count - 1], p2[p2.Count - 2], a, sidewalk)) { detail = "junction at the end refused"; return false; } junctions++; }
        Type connT = sCaw.GetType("WorldBuilderCS.CmdConnectRoadPorts", true);
        object first = null, prev = null;
        int pieces = 0, joined = 0;
        for (int i = 1; i < p2.Count; i++)
        {
            float[] k0, k1, e = p2[i];
            if (prev == null) { k0 = p2[0]; k1 = Lerp(k0, e, 0.4f); }
            else { k0 = Knot(prev, 3); float[] k2p = Knot(prev, 2); k1 = new float[] { 2 * k0[0] - k2p[0], 2 * k0[1] - k2p[1] }; }
            object cmd = sc.Invoke(new object[] { false, terrain, V2(v2, k0), V2(v2, k1), V2(v2, Lerp(k0, e, 0.6f)), V2(v2, e), sidewalk, false });
            if (!(bool)Call(sForm, "SubmitUndoCommand", cmd)) { detail = "piece " + i + " refused by CAW (" + k0[0] + "," + k0[1] + " to " + e[0] + "," + e[1] + ") after " + pieces + " pieces"; return false; }
            object sp = GetP(cmd, "NewRoadSpline");
            if (prev != null && (bool)Call(sForm, "SubmitUndoCommand", Activator.CreateInstance(connT, new object[] { true, prev, 1u, sp, 0u }))) joined++;
            if (first == null) first = sp;
            prev = sp;
            pieces++;
        }
        int snapped = Snap(terrain, v2, first, 0u) + Snap(terrain, v2, prev, 1u);
        detail = "pieces=" + pieces + " joined=" + joined + " junctionsMade=" + junctions + " snapped=" + snapped + " lengthM=" + len.ToString("0") + " " + RoadCounts(world);
        if (junctions > snapped) { detail += " reason=a_junction_end_did_not_snap"; return false; }
        return pieces > 0 && joined == pieces - 1;
    }

    static float[] Lerp(float[] a, float[] b, float t) { return new float[] { a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t }; }
    static object V2(Type t, float[] p) { object v = Activator.CreateInstance(t); t.GetField("x").SetValue(v, p[0]); t.GetField("y").SetValue(v, p[1]); return v; }
    static float[] XY(object v) { return new float[] { (float)v.GetType().GetField("x").GetValue(v), (float)v.GetType().GetField("y").GetValue(v) }; }
    static float[] Knot(object spline, int i) { return XY(Call(spline, "GetKnot", i)); }

    // A junction on its own (tools/seam-roads.ts lays every junction of a road network first, then the roads snap to its
    // ports): x, z in metres, rot radians, sidewalk 1 = footpath junction. Detail: the road counts after it.
    static bool JunctionAt(object world, Dictionary<string, string> a, out string detail)
    {
        if (world == null) { detail = "no world"; return false; }
        if (!(bool)Call(world, "TryEdit")) { detail = "world not editable (TryEdit false)"; return false; }
        object terrain = Call(world, "GetTerrain");
        Type v2 = sCaw.GetType("WorldBuilderCS.CmdCreateRoadSpline", true).GetConstructors()[0].GetParameters()[2].ParameterType;
        Dictionary<string, string> b = new Dictionary<string, string>(a);
        b["junctionRot"] = a.ContainsKey("rot") ? a["rot"] : "0";
        float[] at = new float[] { Num(a, "x", 0f), Num(a, "z", 0f) };
        bool ok = Junction(terrain, v2, at, at, b, a.ContainsKey("sidewalk") && a["sidewalk"] == "1");
        detail = (ok ? "" : "refused by CAW ") + RoadCounts(world);
        return ok;
    }

    static bool Junction(object terrain, Type v2, float[] at, float[] from, Dictionary<string, string> a, bool sidewalk)
    {
        float rot = a.ContainsKey("junctionRot") ? Num(a, "junctionRot", 0f) : (float)Math.Atan2(at[0] - from[0], at[1] - from[1]);
        object cmd = Activator.CreateInstance(sCaw.GetType("WorldBuilderCS.CmdCreateRoadIntersection", true), new object[] { false, terrain, V2(v2, at), rot, sidewalk, false });
        return (bool)Call(sForm, "SubmitUndoCommand", cmd) && GetP(cmd, "NewRoadIntersection") != null;
    }

    // NewRoadTool's end snap, for either end of the road: 1 when that end now joins a junction port.
    static int Snap(object terrain, Type v2, object spline, uint port)
    {
        if (spline == null) return 0;
        MethodInfo can = Method(terrain.GetType(), "CanSnapRoadObjectToAnyEmptyPort", 4);
        object[] args = new object[] { spline, port, null, 0u };
        if (!(bool)can.Invoke(terrain, args) || args[2] == null) return 0;
        string kind = Call(args[2], "GetObjectType").ToString();
        if (kind != "RoadIntersection" && kind != "FootpathIntersection") return 0;
        uint fp = (uint)args[3];
        float[] pos = XY(Call(args[2], "GetPortPosition", fp)), nrm = XY(Call(args[2], "GetPortNormal", fp));
        int end = port == 1 ? 3 : 0, next = port == 1 ? 2 : 1;
        float[] ke = Knot(spline, end), kn = Knot(spline, next);
        object move = Activator.CreateInstance(sCaw.GetType("WorldBuilderCS.CmdTranslateSplineKnots", true), new object[] { true });
        Call(move, "AddMove", spline, end, V2(v2, new float[] { pos[0] - ke[0], pos[1] - ke[1] }));
        Call(move, "AddMove", spline, next, V2(v2, new float[] { pos[0] + nrm[0] * 15f - kn[0], pos[1] + nrm[1] * 15f - kn[1] }));
        Call(sForm, "SubmitUndoCommand", move);
        Type connT = sCaw.GetType("WorldBuilderCS.CmdConnectRoadPorts", true);
        return (bool)Call(sForm, "SubmitUndoCommand", Activator.CreateInstance(connT, new object[] { true, spline, port, args[2], fp })) ? 1 : 0;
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
            + " lots=" + ((ICollection)Call(sForm, "GetAllLots")).Count + " " + RoadCounts(world) + " modified=" + Call(world, "IsModified")
            + " file=" + Call(world, "GetSaveFilePath");
    }

    // A far stand-in (docs/041 bake, OBJK key) placed the way CAW's object tool adds an asset (PlaceNewObjectTool.AddNewAssetInstance:
    // CmdAddDatabaseObject with an OBJK resource key, CreateGameObject), then moved to x, y, z. It lands in the active layer
    // [inferred]. The position is read back: CAW may refuse or clamp a point outside the world square (docs/047 §3.2, I-047-3).
    static bool StandIn(Dictionary<string, string> a, out string detail)
    {
        Type keyT = FindType("Sims3.CSHost.ResourceKey"), cmdT = sCaw.GetType("WorldBuilderCS.CmdAddDatabaseObject", true);
        ulong inst = Convert.ToUInt64(a["instance"].Replace("0x", ""), 16);
        uint group = a.ContainsKey("group") ? Convert.ToUInt32(a["group"].Replace("0x", ""), 16) : 0u;
        object key = Activator.CreateInstance(keyT, new object[] { 0x02DC343Fu /* OBJK */, group, inst });
        object kind = Enum.Parse(cmdT.GetNestedType("KeyType", BF), "kResourceKey");
        object cmd = Activator.CreateInstance(cmdT, BF, null, new object[] { key, kind, a.ContainsKey("name") ? a["name"] : "AtlasStandIn", false }, null);
        if (!(bool)Call(cmd, "CreateGameObject")) { detail = "created=0 (no object for OBJK 0x" + inst.ToString("X16") + ": package not registered?)"; return false; }
        object go = GetF(cmd, "mGameObject");
        float x = Num(a, "x", 0f), y = Num(a, "y", 0f), z = Num(a, "z", 0f);
        SetP(go, "PositionX", x); SetP(go, "PositionY", y); SetP(go, "PositionZ", z);
        float gx = (float)GetP(go, "PositionX"), gz = (float)GetP(go, "PositionZ");
        detail = "created=1 posX=" + gx.ToString("0.0") + " posZ=" + gz.ToString("0.0") + " instance=0x" + inst.ToString("X16");
        return Math.Abs(gx - x) < 1 && Math.Abs(gz - z) < 1;
    }

    static float WorldSide(object world)
    {
        object c = Call(world, "GetCenter");
        return 2 * Math.Max((float)c.GetType().GetField("x").GetValue(c), (float)c.GetType().GetField("z").GetValue(c));
    }

    // Terrain undo memory (docs/047 §1.2, CW-1): undoLimit=n calls the terrain's SetUndoStackLimit as CAW's scene init does
    // (with the B7 UndoLimit switch on, the patched native function clamps it); strokes=n runs n sculpt-stroke backups (the
    // two calls CAW's brush command makes around a stroke: each copies the whole heightmap). The detail reads the limit the
    // native heightmap holds back ([[[native+0x64]+8]+0x3C], -999 when a pointer is null) and private memory around the strokes.
    static bool Undo(object world, Dictionary<string, string> a, out string detail)
    {
        if (world == null) { detail = "no world"; return false; }
        object terrain = Call(world, "GetTerrain");
        if (terrain == null) { detail = "no terrain"; return false; }
        if (a.ContainsKey("undoLimit")) Call(terrain, "SetUndoStackLimit", a["undoLimit"]);
        int strokes = a.ContainsKey("strokes") ? int.Parse(a["strokes"]) : 0;
        Process me = Process.GetCurrentProcess();
        long before = me.PrivateMemorySize64 >> 20;
        for (int i = 0; i < strokes; i++) { Call(terrain, "BackupCurrentHeightData"); Call(terrain, "BackupUpdatedHeightData"); }
        me.Refresh();
        long after = me.PrivateMemorySize64 >> 20;
        int w, h, lim = NativeUndo(terrain, out w, out h);
        detail = "limitNative=" + lim + " samples=" + w + "x" + h + " strokes=" + strokes + " privBeforeMB=" + before + " privAfterMB=" + after
            + " deltaMB=" + (after - before) + " virtMB=" + (me.VirtualMemorySize64 >> 20) + " peakVirtMB=" + (me.PeakVirtualMemorySize64 >> 20);
        return lim != -999;
    }
    static int NativeUndo(object terrain, out int w, out int h)
    {
        w = h = 0;
        IntPtr obj = (IntPtr)GetF(GetF(terrain, "mTerrainWrap"), "mNativeObj");
        IntPtr t = obj == IntPtr.Zero ? IntPtr.Zero : Marshal.ReadIntPtr(obj, 0x64);
        IntPtr map = t == IntPtr.Zero ? IntPtr.Zero : Marshal.ReadIntPtr(t, 8);
        if (map == IntPtr.Zero) return -999;
        w = Marshal.ReadInt32(map, 0x14); h = Marshal.ReadInt32(map, 0x18);
        return Marshal.ReadInt32(map, 0x3C);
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
    static void SetP(object o, string name, object v) { o.GetType().GetProperty(name, BF).SetValue(o, v, null); }
    static Type FindType(string name)
    {
        foreach (Assembly asm in AppDomain.CurrentDomain.GetAssemblies()) { Type t = asm.GetType(name, false); if (t != null) return t; }
        throw new TypeLoadException(name + " in no loaded assembly");
    }
    static float Num(Dictionary<string, string> a, string k, float d) { return a.ContainsKey(k) ? float.Parse(a[k], System.Globalization.CultureInfo.InvariantCulture) : d; }
    static string Short(object e) { string s = e == null ? "" : e.ToString(); return s.Length > 3000 ? s.Substring(0, 3000) : s; }

    // ---- log ----


    // One mem line: private/working set from the process counters, commit/reserve/largest free block from a VirtualQuery walk
    // of this process (the host runs inside CAW.exe). commitMB = committed address space, freeMaxMB = fragmentation signal.
    static void MemSample()
    {
        try
        {
            Process me = Process.GetCurrentProcess();
            long commit = 0, reserve = 0, freeMax = 0, a = 0, freeTotal = 0, high = 0, top = UserTop();
            MEMORY_BASIC_INFORMATION mbi;
            // new IntPtr(long) throws past 2 GB in a 32-bit process: the walk above 0x7FFFFFFF (LAA) needs the int form
            while (a < top && VirtualQuery(new IntPtr(unchecked((int)(uint)a)), out mbi, (UIntPtr)Marshal.SizeOf(typeof(MEMORY_BASIC_INFORMATION))) != UIntPtr.Zero)
            {
                long sz = (long)(uint)mbi.RegionSize;
                if (mbi.State == 0x1000) commit += sz; else if (mbi.State == 0x2000) reserve += sz; else if (mbi.State == 0x10000) { freeTotal += sz; if (sz > freeMax) freeMax = sz; }
                if (mbi.State != 0x10000) high = (long)(uint)mbi.BaseAddress + sz;
                a = (long)(uint)mbi.BaseAddress + sz;
            }
            Log("mem", "sample", "privMB", me.PrivateMemorySize64 >> 20, "virtMB", me.VirtualMemorySize64 >> 20,
                "peakVirtMB", me.PeakVirtualMemorySize64 >> 20, "wsMB", me.WorkingSet64 >> 20, "commitMB", commit >> 20, "reserveMB", reserve >> 20,
                "freeMaxMB", freeMax >> 20, "freeTotalMB", freeTotal >> 20, "highMB", high >> 20, "maxAppMB", a >> 20, "wow64", sWow64 ? 1 : 0, "imageLaa", ImageLaa() ? 1 : 0, "step", sBusy ? (int)sStepNo : 0);
        }
        catch { }
    }
    // GetSystemInfo top of the user range: used only outside WOW64 (UserTop)
    [StructLayout(LayoutKind.Sequential)] struct SYSTEM_INFO32 { public uint OemId, PageSize, MinApp, MaxApp, ActiveMask, Processors, ProcType, AllocGran; public ushort Level, Rev; }
    [DllImport("kernel32.dll")] static extern void GetSystemInfo(out SYSTEM_INFO32 si);
    static long MaxAppAddress() { SYSTEM_INFO32 si; GetSystemInfo(out si); return (long)si.MaxApp; }
    // The walk asks up to 0xFFFEFFFF under WOW64 (the 4 GB user range a Large Address Aware image gets) and stops where VirtualQuery
    // refuses: the end of the walk is the real user range of this process (the host process, CAW runs inside it), whatever the
    // system info says. imageLaa = IMAGE_FILE_LARGE_ADDRESS_AWARE in the header of this process image (the host exe, not CAW.exe).
    [DllImport("kernel32.dll")] static extern bool IsWow64Process(IntPtr h, out bool wow64);
    static readonly bool sWow64 = Wow64();
    static bool Wow64() { bool w; try { return IsWow64Process(Process.GetCurrentProcess().Handle, out w) && w; } catch { return false; } }
    static long UserTop() { return sWow64 ? 0xFFFEFFFFL : MaxAppAddress(); }
    static bool ImageLaa() { IntPtr b = Process.GetCurrentProcess().MainModule.BaseAddress; int pe = Marshal.ReadInt32(b, 0x3C); return (Marshal.ReadInt16(b, pe + 22) & 0x20) != 0; }
    [StructLayout(LayoutKind.Sequential)] struct MEMORY_BASIC_INFORMATION { public IntPtr BaseAddress, AllocationBase; public uint AllocationProtect; public IntPtr RegionSize; public uint State, Protect, Type; }
    [DllImport("kernel32.dll")] static extern UIntPtr VirtualQuery(IntPtr addr, out MEMORY_BASIC_INFORMATION mbi, UIntPtr len);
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
                if (tick % 4 == 0) MemSample();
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
                // Close hang: CAW left its loop but its shutdown never returned (seen 2026-11-26, 4.5 min "not responding" after a
                // good save). Log where the UI thread sits, write a dump, and end the process ourselves: everything the job
                // asked for is done and saved by now, and the runner still starts the next run (the reopen).
                if (sCloseAt != DateTime.MinValue && !hangLogged && (DateTime.Now - sCloseAt).TotalSeconds > 5 && tick % 2 == 0) CloseHelp();
                if (sCloseAt != DateTime.MinValue && !hangLogged && (DateTime.Now - sCloseAt).TotalSeconds > sCloseTimeoutS)
                {
                    hangLogged = true;
                    string stack = "";
                    try
                    {
#pragma warning disable 618
                        sUiManaged.Suspend();
                        try { stack = new StackTrace(sUiManaged, false).ToString(); } finally { sUiManaged.Resume(); }
#pragma warning restore 618
                    }
                    catch (Exception e) { stack = "no managed stack: " + e.Message; }
                    string cdump = Path.Combine(Path.GetDirectoryName(Path.GetFullPath(((FileStream)sLog.BaseStream).Name)), "hang-close.dmp");
                    bool cwrote = false;
                    using (FileStream fs = new FileStream(cdump, FileMode.Create, FileAccess.ReadWrite))
                        cwrote = MiniDumpWriteDump(me.Handle, (uint)me.Id, fs.SafeFileHandle.DangerousGetHandle(), 0x1000 /* WithThreadInfo */, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero);
                    int game = 0;
                    try { game = Process.GetProcessesByName("TS3W").Length + Process.GetProcessesByName("TS3").Length; } catch { }
                    Log("hang", "close", "afterS", sCloseTimeoutS, "uiThread", sUiThread, "game", game, "dump", cwrote ? cdump : "", "stack", Short(stack));
                    lock (sLogLock) sLog.Flush();
                    me.Kill();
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
        sRegHook = RegHook;
        IntPtr was;
        int slots = PatchImport(mod, "ADVAPI32.dll", "RegQueryValueExW", Marshal.GetFunctionPointerForDelegate(sRegHook), out was);
        Log("gamedir", slots > 0 ? "hook" : "nohook", "staleRegistry", sStaleDir ?? "", "gameDir", sGameDir, "slots", slots);
    }

    // Points one import slot of a loaded module at another function (in memory, this process only). Returns the slots changed.
    static int PatchImport(IntPtr mod, string dll, string func, IntPtr to, out IntPtr was)
    {
        was = IntPtr.Zero;
        long b = mod.ToInt64();
        int nt = Marshal.ReadInt32(mod, 0x3C), imp = Marshal.ReadInt32(mod, nt + 0x80);   // PE32 import directory RVA
        int slots = 0;
        for (int d = imp; Marshal.ReadInt32(mod, d + 12) != 0; d += 20)
        {
            if (!Marshal.PtrToStringAnsi((IntPtr)(b + Marshal.ReadInt32(mod, d + 12))).Equals(dll, StringComparison.OrdinalIgnoreCase)) continue;
            int names = Marshal.ReadInt32(mod, d), iat = Marshal.ReadInt32(mod, d + 16);
            for (int i = 0; ; i++)
            {
                int n = Marshal.ReadInt32(mod, names + i * 4);
                if (n == 0) break;
                if (n < 0 || Marshal.PtrToStringAnsi((IntPtr)(b + n + 2)) != func) continue;
                IntPtr slot = (IntPtr)(b + iat + i * 4);
                was = Marshal.ReadIntPtr(slot);
                WritePtr(slot, to);
                slots++;
            }
        }
        return slots;
    }

    static void WritePtr(IntPtr slot, IntPtr value)
    {
        uint old;
        VirtualProtect(slot, (UIntPtr)4, 0x04 /* PAGE_READWRITE */, out old);
        Marshal.WriteIntPtr(slot, value);
        VirtualProtect(slot, (UIntPtr)4, old, out old);
    }

    // ---- the engine's Direct3D device, for viewport pictures ----
    // The engine DLL imports Direct3DCreate9 by name. Its import slot goes through D3DCreate, which swaps the CreateDevice
    // entry of the returned object's method table for OnCreateDevice; that one remembers the device. Nothing is drawn or
    // changed: the device is only read when a screenshot step asks.
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate IntPtr D3DCreateDelegate(uint sdk);
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int CreateDeviceDelegate(IntPtr self, uint adapter, int type, IntPtr hwnd, uint flags, IntPtr pp, IntPtr ppDevice);
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int GetSurfaceDelegate(IntPtr self, uint a, uint b, int type, out IntPtr surface);       // GetBackBuffer
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int GetTargetDelegate(IntPtr self, uint index, out IntPtr surface);                     // GetRenderTarget
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int GetDescDelegate(IntPtr self, [Out] int[] desc);
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int CreateTargetDelegate(IntPtr self, int w, int h, int format, int ms, int quality, int lockable, out IntPtr surface, IntPtr shared);
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int CreatePlainDelegate(IntPtr self, int w, int h, int format, int pool, out IntPtr surface, IntPtr shared);
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int StretchDelegate(IntPtr self, IntPtr src, IntPtr srcRect, IntPtr dst, IntPtr dstRect, int filter);
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int CopyDelegate(IntPtr self, IntPtr target, IntPtr dest);                              // GetRenderTargetData
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int LockDelegate(IntPtr self, [Out] int[] locked, IntPtr rect, int flags);
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int SelfDelegate(IntPtr self);                                                          // UnlockRect, Release
    static D3DCreateDelegate sD3DCreateHook, sD3DCreateReal;
    static CreateDeviceDelegate sCreateDeviceHook, sCreateDeviceReal;
    static IntPtr sDevice = IntPtr.Zero;

    static void HookD3D(string dir)
    {
        IntPtr mod = LoadLibrary(Path.Combine(dir, "Sims3Common.dll"));
        if (mod == IntPtr.Zero) { Log("d3d", "nohook", "why", "LoadLibrary Sims3Common.dll failed " + Marshal.GetLastWin32Error()); return; }
        sD3DCreateHook = D3DCreate;
        IntPtr was;
        int slots = PatchImport(mod, "d3d9.dll", "Direct3DCreate9", Marshal.GetFunctionPointerForDelegate(sD3DCreateHook), out was);
        if (slots > 0) sD3DCreateReal = (D3DCreateDelegate)Marshal.GetDelegateForFunctionPointer(was, typeof(D3DCreateDelegate));
        Log("d3d", slots > 0 ? "hook" : "nohook", "slots", slots);
    }

    static IntPtr D3DCreate(uint sdk)
    {
        IntPtr d3d = sD3DCreateReal(sdk);
        try
        {
            if (d3d != IntPtr.Zero && sCreateDeviceReal == null)
            {
                IntPtr slot = (IntPtr)(Marshal.ReadIntPtr(d3d).ToInt64() + 16 * 4);   // IDirect3D9::CreateDevice
                sCreateDeviceReal = (CreateDeviceDelegate)Marshal.GetDelegateForFunctionPointer(Marshal.ReadIntPtr(slot), typeof(CreateDeviceDelegate));
                sCreateDeviceHook = OnCreateDevice;
                WritePtr(slot, Marshal.GetFunctionPointerForDelegate(sCreateDeviceHook));
            }
        }
        catch (Exception e) { Log("exception", "d3dcreate", "text", Short(e)); }
        return d3d;
    }

    static int OnCreateDevice(IntPtr self, uint adapter, int type, IntPtr hwnd, uint flags, IntPtr pp, IntPtr ppDevice)
    {
        int hr = sCreateDeviceReal(self, adapter, type, hwnd, flags, pp, ppDevice);
        try
        {
            if (hr == 0 && ppDevice != IntPtr.Zero)
            {
                sDevice = Marshal.ReadIntPtr(ppDevice);
                Log("d3d", "device", "w", Marshal.ReadInt32(pp), "h", Marshal.ReadInt32(pp, 4), "format", Marshal.ReadInt32(pp, 8), "multisample", Marshal.ReadInt32(pp, 16), "windowed", Marshal.ReadInt32(pp, 32));
            }
            else Log("d3d", "nodevice", "hr", "0x" + hr.ToString("X8"));
        }
        catch (Exception e) { Log("exception", "createdevice", "text", Short(e)); }
        return hr;
    }

    static Delegate Vt(IntPtr obj, int index, Type t) { return Marshal.GetDelegateForFunctionPointer(Marshal.ReadIntPtr(Marshal.ReadIntPtr(obj), index * 4), t); }
    static void Release(IntPtr obj) { if (obj != IntPtr.Zero) ((SelfDelegate)Vt(obj, 2, typeof(SelfDelegate)))(obj); }

    // Saves the current render target (else the back buffer) as a PNG. Returns "size=WxH ..." or the reason it failed.
    static string SaveBackBuffer(string path)
    {
        if (sDevice == IntPtr.Zero) return "no Direct3D device seen (hook missed)";
        IntPtr src = IntPtr.Zero, resolved = IntPtr.Zero, mem = IntPtr.Zero;
        try
        {
            string from = "target";
            int hr = ((GetTargetDelegate)Vt(sDevice, 38, typeof(GetTargetDelegate)))(sDevice, 0, out src);
            if (hr != 0 || src == IntPtr.Zero)
            {
                from = "backbuffer";
                hr = ((GetSurfaceDelegate)Vt(sDevice, 18, typeof(GetSurfaceDelegate)))(sDevice, 0, 0, 0, out src);
                if (hr != 0) return "GetBackBuffer hr=0x" + hr.ToString("X8");
            }
            int[] desc = new int[8];   // Format, Type, Usage, Pool, MultiSampleType, MultiSampleQuality, Width, Height
            ((GetDescDelegate)Vt(src, 12, typeof(GetDescDelegate)))(src, desc);
            int w = desc[6], h = desc[7], format = desc[0];
            if (format != 21 && format != 22) return "surface format " + format + " is not 32-bit RGB";
            IntPtr read = src;
            if (desc[4] != 0)
            {
                // multisampled: resolve into a plain target first
                hr = ((CreateTargetDelegate)Vt(sDevice, 28, typeof(CreateTargetDelegate)))(sDevice, w, h, format, 0, 0, 0, out resolved, IntPtr.Zero);
                if (hr != 0) return "CreateRenderTarget hr=0x" + hr.ToString("X8");
                hr = ((StretchDelegate)Vt(sDevice, 34, typeof(StretchDelegate)))(sDevice, src, IntPtr.Zero, resolved, IntPtr.Zero, 0);
                if (hr != 0) return "StretchRect hr=0x" + hr.ToString("X8");
                read = resolved;
            }
            hr = ((CreatePlainDelegate)Vt(sDevice, 36, typeof(CreatePlainDelegate)))(sDevice, w, h, format, 2 /* system memory */, out mem, IntPtr.Zero);
            if (hr != 0) return "CreateOffscreenPlainSurface hr=0x" + hr.ToString("X8");
            hr = ((CopyDelegate)Vt(sDevice, 32, typeof(CopyDelegate)))(sDevice, read, mem);
            if (hr != 0) return "GetRenderTargetData hr=0x" + hr.ToString("X8");
            int[] locked = new int[2];   // Pitch, pBits
            hr = ((LockDelegate)Vt(mem, 13, typeof(LockDelegate)))(mem, locked, IntPtr.Zero, 0x10 /* read only */);
            if (hr != 0) return "LockRect hr=0x" + hr.ToString("X8");
            try
            {
                using (Bitmap bmp = new Bitmap(w, h, locked[0], PixelFormat.Format32bppRgb, (IntPtr)locked[1])) bmp.Save(path, ImageFormat.Png);
            }
            finally { ((SelfDelegate)Vt(mem, 14, typeof(SelfDelegate)))(mem); }
            return "size=" + w + "x" + h + " from=" + from + " multisample=" + desc[4];
        }
        catch (Exception e) { return "exception " + e.Message; }
        finally { Release(mem); Release(resolved); Release(src); }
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
    [DllImport("kernel32.dll", CharSet = CharSet.Ansi)] static extern IntPtr GetProcAddress(IntPtr module, string name);
    [DllImport("kernel32.dll")] static extern bool VirtualProtect(IntPtr addr, UIntPtr size, uint prot, out uint old);

    // ---- close hang: the engine's pipe listener ----
    // Cause of the close hang (dump of 2026-11-26, docs/009 §10): the engine runs a named-pipe server for the launcher
    // ("gameserver" / "launcherserver" under \\.\pipe, the same names in the game and in CAW). Its listener thread sits in a
    // blocking ConnectNamedPipe; the engine's shutdown wakes it by connecting to the pipe name as a client and then waits
    // for the thread to end. When another process holds an instance of the same pipe name (a running game), that
    // wake-up connect can land on the other process's instance; CAW's listener is never woken and the shutdown waits
    // forever. Help: once the close has been pending for 5 s, cancel the pending blocking I/O of our own threads
    // (CancelSynchronousIo; only threads that have one are affected). The listener's ConnectNamedPipe returns, it sees
    // the stop flag and ends, and CAW exits normally. Nothing is sent to the pipe, so a running game is not touched.
    static int sCloseHelps;

    static void CloseHelp()
    {
        int cancelled = 0;
        uint self = GetCurrentThreadId();
        foreach (ProcessThread t in Process.GetCurrentProcess().Threads)
        {
            if ((uint)t.Id == self || (uint)t.Id == sUiThread) continue;
            IntPtr h = OpenThread(0x0001 /* THREAD_TERMINATE, what CancelSynchronousIo asks for */, false, (uint)t.Id);
            if (h == IntPtr.Zero) continue;
            if (CancelSynchronousIo(h)) cancelled++;
            CloseHandle(h);
        }
        sCloseHelps++;
        Log("closehelp", "cancel", "try", sCloseHelps, "threads", cancelled, "pendingS", (int)(DateTime.Now - sCloseAt).TotalSeconds, "pipes", EnginePipes());
    }

    // The engine's pipe names for this user and whether an instance exists (WaitNamedPipe: listening, busy or absent).
    static string EnginePipes()
    {
        StringBuilder sb = new StringBuilder();
        foreach (string leaf in new string[] { "gameserver", "launcherserver" })
        {
            string name = "\\\\.\\pipe\\" + System.Environment.UserName + "\\" + leaf;
            bool up = WaitNamedPipeW(name, 1);
            int err = Marshal.GetLastWin32Error();
            sb.Append(leaf).Append('=').Append(up ? "listening" : err == 2 ? "absent" : err == 121 ? "busy" : "error" + err).Append(' ');
        }
        return sb.ToString().Trim();
    }

    // Harness test only (ATLAS_CAW_TEST_PIPE=gameserver): hold an older instance of the engine's pipe name, as a running game
    // does, so the engine's own wake-up connect lands here and its shutdown hangs. Made with the engine's parameters.
    static void StartTestPipe(string name)
    {
        name = "\\\\.\\pipe\\" + System.Environment.UserName + "\\" + name;
        IntPtr pipe = CreateNamedPipeW(name, 1, 6, 0xff, 0x400, 0x400, 200, IntPtr.Zero);
        Log("testpipe", pipe == (IntPtr)(-1) ? "failed" : "listening", "name", name, "error", pipe == (IntPtr)(-1) ? Marshal.GetLastWin32Error() : 0);
        if (pipe == (IntPtr)(-1)) return;
        Thread t = new Thread(delegate()
        {
            for (int n = 1; ; n++)
            {
                bool ok = ConnectNamedPipe(pipe, IntPtr.Zero);
                Log("testpipe", "connected", "n", n, "ok", ok ? 1 : 0, "closing", sCloseAt != DateTime.MinValue ? 1 : 0);
                Thread.Sleep(200);
                DisconnectNamedPipe(pipe);
                if (n > 50) return;
            }
        });
        t.IsBackground = true;
        t.Start();
    }

    [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr OpenThread(uint access, bool inherit, uint tid);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool CancelSynchronousIo(IntPtr thread);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr CreateNamedPipeW(string name, uint open, uint mode, uint max, uint outSize, uint inSize, uint timeout, IntPtr sa);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool ConnectNamedPipe(IntPtr pipe, IntPtr overlapped);
    [DllImport("kernel32.dll")] static extern bool DisconnectNamedPipe(IntPtr pipe);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool WaitNamedPipeW(string name, uint ms);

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
    struct POINT { public int x, y; }
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(POINT p);
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr h, uint flags);
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
    [DllImport("dbghelp.dll", SetLastError = true)] static extern bool MiniDumpWriteDump(IntPtr process, uint pid, IntPtr file, uint type, IntPtr ex, IntPtr user, IntPtr cb);
}
