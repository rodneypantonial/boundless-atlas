// Boundless Atlas script half of the paged-lot probe (docs/007 P1, docs/016 §4, docs/020). It does nothing unless
// atlas.asi runs with [PagedLots] Probe=1: without the asi (or with the switch off) the internal calls below are not
// registered, the first one throws and the probe stays idle.
//
// What lives here and why: everything that needs script state. Which lot may be paged (household, active, pinned,
// Sim references), the object census before and after, the boundary tokens seeded into EA's writer, the destroy
// through EA's own script path, and the dangling-reference walk. The native half (native/atlas/pagedlots.cpp) owns the
// calls into TS3W.exe and every file.
//
// Household Sims: a lot is refused when it is the active lot, a home or property of the active household, when the
// active household is unknown, when any Sim is on it, lives on it, routes to it, or holds an interaction, posture or
// exit slot on it, and when anything reachable from the household's Sims, descriptions or the household object is on
// it. Before the first destroy every object of the lot is checked one by one. [Experimental] HouseholdToo never
// applies: this is a destroy and a recreate.
//
// A step that leaves the world in an unknown state (a native fault, EA's save cycle left open, a page-in that
// created part of a lot, unresolved tokens) sets the damaged flag: every later command is refused and the harness
// entry points fail, so a test never goes on to save that session.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;
using Sims3.Gameplay.Abstracts;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.ActorSystems;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Interactions;
using Sims3.Gameplay.Interfaces;
using Sims3.SimIFace;

namespace Atlas
{
    // Registered by atlas.asi (mono_add_internal_call) once the script host exists, only with [PagedLots] Probe=1.
    public static partial class Native
    {
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Version();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Log(string line);
        // file-drop command: 0 none, else a command code (PagedLots.kCmd*), argument through PollArg
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Poll();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern ulong PollArg();
        // native lot object vector (what EA's lot save writes): count, or -1 lot not found; id by index
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int LotCount(ulong lotId);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern ulong LotObject(ulong lotId, int index);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Inspect();
        // page-out: Begin opens the page package and begins EA's script save cycle (the writer exists after it);
        // Write runs EA's lot object save, ends the cycle, checks the package and writes the header. 0 = ok.
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int OutBegin(ulong lotId, string saveId, string world, ulong gameGuid, long simTicks);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int OutWrite(int objectCount, uint censusHash);
        // the last page on disk, checked in full (header, length, CRC, index) and for this lot: 0 = good
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int PageOk(ulong lotId);
        // page-in of the last written page into the running game it was written by: 0 = ok
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int In(ulong gameGuid, string world);
        // last page header on disk: 0 lot id low, 1 lot id high, 2 count, 3 census hash; 0 when none
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern uint Last(int what);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int FarM();
        // [PagedLots] LotRect (docs/058 G-666): 1 = Dist measures to the lot rectangle
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int LotRect();
        // deletes the probe's page files and the last-page pointer; returns the number of files removed, -1 refused
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Clean();
        // imposter dirty byte of the lot (docs/021): 0 note it, 1 / 2 put it back after drop / page-in; returns the byte read
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Imposter(ulong lotId, int op);
        // one address-space line in the log for this step; "after in" lines are compared between cycles
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int Mem(string tag);
        // performance counter in microseconds (the game's class library has no Stopwatch)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern ulong Micros();
        // loader A (native/atlas/loadera.inl, Atlas docs/023 §9): Begin returns 1 when our path is in flight (then
        // Step once per tick until it returns something else), else the final code of EA's path or a refusal
        // maxPerTick: cap on the release batch (0 = none; the harness sets 1 to hold a page-in open for its save test)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int LoadABegin(ulong gameGuid, string world, int tickBaseUs, int maxPerTick);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int LoadAStep();
        // releases every parked proxy and resets; returns the state it was in
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int LoadAAbort();
        // path of the last loadA: 0 none, 1 EA's, 2 loader A
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int LoadAPath();
        // logs the "loadA status" line, returns the state (0 idle)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int LoadAStatus();
        // releases every parked proxy now (a household, selected or unknown Sim near or referring to the lot); 1 = done
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int LoadAHurry(string why);
        // the save bracket handler (SaveBracket, order 10): -1 is loader A on (0) / off (-1); 1 latch + release all, 2 count, 3 block the save (timeout), 0 unlatch + unblock
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int LoadASaveDrain(int phase);
        // born paged (born.inl, docs/036): -1 off; the lots empty by born paged; their ids and vanilla count (0) / class census (1)
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int BornCount();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern ulong BornId(int index);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern uint BornExpect(ulong lotId, int what);
        // page-in from the world file through loader A's dispatch: 1 = in flight (LoadAStep each tick), else the final code
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int BornBegin(ulong lotId, ulong gameGuid, string world, int tickBaseUs, int maxPerTick);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int BornDone(ulong lotId, int rc, int censusOk);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int BornGate();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int BornSave(int op, string saveId, string world, ulong gameGuid, long clockTicks);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int BornOpen(string saveId, string world, ulong gameGuid, long clockTicks);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int BornMark(int op, ulong lotId, uint objects, uint census, uint worth);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int BornQuit();
        // our own script stream reader (native/atlas/streamreader.inl, docs/035): switch values; loader A's stage; the page's script stream
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int OwnReader(int what);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int LoadAState();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int ScriptStream(byte[] dst, int cap);
        // CtorRules=5: has the class's type initializer run (1), not yet (0), unknown (-1); type handle, name, namespace
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int ClassInited(IntPtr type, string name, string ns);
    }

    public class Instantiator
    {
        [Tunable] protected static bool kInstantiator = false;

        // docs/052 §4.2: the 0.3.20 smoke showed no script-half line at all and Groups "waiting" 0 with FreezeLeftBehind=1, so this
        // body never reached Freeze.Boot [inferred]. The boots below therefore run each in its own delegate under Guard (a
        // class that fails to load or initialise stops only its step and names itself), the stage is kept for Groups, and
        // the first line goes out through Say, which keeps lines said before the log call is registered.
        static Instantiator()
        {
            AtlasNative.Stage = "cctor";
            Step("script load", "pkg line", SayPkg);
            Step("script load", "reader", delegate { OwnReader.Install("instantiator"); }); // before the first world load compiles BeginLoadObjects
            World.OnStartupAppEventHandler += delegate { try { OwnReader.Install("startup-app"); } catch (Exception) { } };
            Step("script load", "freeze", delegate { Freeze.Boot(); });  // [Regions] FreezeLeftBehind (Freeze.cs): swaps go in here, before the game compiles the methods
            Step("script load", "oop", delegate { Oop.Report(false); }); // docs/025 D6 (Oop.cs): idle unless [PagedLots] Oop=1; answers D6 at script load
            Step("script load", "fardesc", delegate { FarDesc.Boot(); });  // [FarDesc] Enable (FarDesc.cs, docs/045): by-id swaps go in here, before the game compiles the methods
            World.OnStartupAppEventHandler += delegate { AtlasNative.Stage = "startup-app"; };
            World.OnWorldLoadStartedEventHandler += delegate { AtlasNative.Stage = "load-start"; };
            World.OnStartupAppEventHandler += delegate { Freeze.BootLate(); FarDesc.BootLate(); };
            World.OnStartupAppEventHandler += delegate { try { AtlasNative.Pump("startup-app"); } catch (Exception) { } }; // boots waiting for registration (docs/031 §16.2)
            // second start path (docs/052 §4.1): armed from other events than load finished, and by the harness's State read
            World.OnStartupAppEventHandler += delegate { Step("startup", "start watch", delegate { StartWatch.Arm(false); }); Step("startup", "pkg line", SayPkg); };
            World.OnWorldLoadStartedEventHandler += delegate { sLoadRan = false; Step("load start", "houseboat", delegate { HouseboatGuard.LoadStarted(); }); Step("load start", "start watch", delegate { StartWatch.Arm(true); }); };
            World.OnWorldLoadStartedEventHandler += delegate { try { Oop.Report(true); } catch (Exception) { } }; // first: with Oop=1 the held boots run here
            // after Oop.Report: with Oop=1 loader A installs at the release, and OwnReader(5) stays 0 until then
            World.OnWorldLoadStartedEventHandler += delegate { try { OwnReader.Install("world-load-started"); } catch (Exception) { } };
            World.OnWorldLoadStartedEventHandler += delegate { Freeze.BootLate(); };
            World.OnWorldLoadStartedEventHandler += delegate { try { AtlasNative.Pump("world-load-started"); } catch (Exception) { } };
            // Each step in its own delegate and try (ReadyCore.Guard, docs/052 §4.1): a step that throws or fails to compile
            // stops only itself and says so; the task starts come before every other load-finished handler of ours.
            World.OnWorldLoadFinishedEventHandler += delegate { sLoadRan = true; Step("load", "pkg line", SayPkg); Step("load", "ready wait", delegate { AtlasNative.WorldLoaded(); }); }; // in-world wait task and timeout
            World.OnWorldQuitEventHandler += delegate { sLoadRan = false; Step("quit", "ready wait", delegate { AtlasNative.WorldQuit(); }); };
            World.OnWorldLoadFinishedEventHandler += delegate
            {
                Step("load", "oop notice", delegate { Oop.NoticeIfNeeded(); });
                Step("load", "p1 task", delegate { PollTask.Start(); });
                Step("load", "rings task", delegate { RingsTask.Start(); });
                Step("load", "rebase task", delegate { RebaseTask.Start(); });
                Step("load", "long route task", delegate { LongRouteTask.Start(); });
            };
            World.OnWorldLoadFinishedEventHandler += delegate { Step("load", "houseboat", delegate { HouseboatGuard.OnLoadFinished(); }); };  // docs/057 HB-0..HB-2 switch and strip line
            World.OnWorldQuitEventHandler += delegate { Step("quit", "houseboat", delegate { HouseboatGuard.WorldQuit(); }); };  // docs/057: drop the last boat points
            World.OnWorldQuitEventHandler += delegate
            {
                Step("quit", "p1 task", delegate { PollTask.Halt(); });
                Step("quit", "p1", delegate { PagedLots.WorldQuit(); });
                Step("quit", "oop", delegate { Oop.WorldQuit(); });
                Step("quit", "rings task", delegate { RingsTask.Quit(); });
                Step("quit", "rebase task", delegate { RebaseTask.Halt(); });
                Step("quit", "long route task", delegate { LongRouteTask.Halt(); });
            };
            Step("script load", "seed", delegate { SeedSims.Boot(); });  // [Regions] SeedSims (SeedSims.cs): event handlers only; the switch is read at world load. After the task starts above
            World.OnWorldLoadFinishedEventHandler += delegate { AtlasNative.Stage = "load-finished"; };
            AtlasNative.Stage = "cctor done";
        }

        static void Step(string when, string what, ReadyCore.Step step)
        {
            Exception x;
            string e = ReadyCore.Guard(what, step, out x);
            if (e == null) return;
            // AtlasNative only (no other Atlas class), so a class whose type initializer failed still gets its line
            string init = ReadyCore.InitFailText(what, x);
            try { AtlasNative.Say(init ?? "atlas: world " + when + ": " + e); } catch (Exception) { }
        }

        // Script half build id (tools/build-mod.ts hashes the sources): one line per session, said at script load; Say keeps
        // it until the log call is registered (docs/052 §4.2).
        static bool sPkgSaid;
        static void SayPkg()
        {
            if (sPkgSaid) return;
            sPkgSaid = true;
            AtlasNative.Say("atlas:script pkg=" + BuildId.Pkg + " (script half " + PagedLots.kScriptBuild + ")");
        }

        internal static bool sLoadRan;  // our load-finished handler ran in this world

        // Run by StartWatch once the world is live: starts each task the load-finished handler should have started.
        internal static void Fallback()
        {
            string why = sLoadRan ? "load finished ran, a task was not running" : "load finished never reached our handler: a handler ahead of ours threw";
            if (!sLoadRan) { sLoadRan = true; Step("fallback", "pkg line", SayPkg); Step("fallback", "ready wait", delegate { AtlasNative.WorldLoaded(); }); }
            string errs;
            string started = ReadyCore.StartMissing(
                ReadyCore.kFallback,
                new ReadyCore.Check[] { delegate { return PollTask.Running; }, delegate { return RingsTask.Running; }, delegate { return RebaseTask.Running; }, delegate { return LongRouteTask.Running; },
                    delegate { return HouseboatGuard.Loaded; } },
                new ReadyCore.Step[] { delegate { PollTask.Start(); }, delegate { RingsTask.Start(); }, delegate { RebaseTask.Start(); }, delegate { LongRouteTask.Start(); },
                    delegate { HouseboatGuard.OnLoadFinished(); } },
                out errs);
            if (errs != null) AtlasNative.Say("atlas: world load: fallback: " + errs);
            if (started.Length == 0) return;
            string line = "started by fallback (" + why + "): " + started;
            if (started.IndexOf("p1 task") >= 0) PollTask.Why = line;
            AtlasNative.Say("atlas: world load: " + line);
        }
    }

    // Second start path (docs/052 §4.1). EA's load-finished multicast can be cut by a handler of another mod ahead of
    // ours. This task is added at app start, at world load start and by PagedLots.State (none of them load finished).
    // Once the world has been live and unpaused for kLiveMs (never in CAS, build, Edit Town, menus, travel or a pause)
    // it runs Instantiator.Fallback once per world and ends; Fallback starts only tasks that are not running.
    public class StartWatch : Task
    {
        public const int kLiveMs = 15000;
        static StartWatch sInstance;
        static int sBeat;  // TickCount of the watch's last pass: a watch the simulator dropped stops counting

        // replace: a new watch takes over (world load start: one per world); else only when none is alive
        public static void Arm(bool replace)
        {
            if (!replace && sInstance != null && unchecked(System.Environment.TickCount - sBeat) < 5000) return;
            sInstance = new StartWatch();
            sBeat = System.Environment.TickCount;
            Simulator.AddObject(sInstance);
        }

        static bool Live()
        {
            try
            {
                return Sims3.Gameplay.GameStates.IsLiveState && !Sims3.Gameplay.GameStates.IsTravelling && !Sims3.Gameplay.GameStates.IsGameShuttingDown
                    && Household.ActiveHousehold != null && Sims3.Gameplay.Gameflow.CurrentGameSpeed != Sims3.SimIFace.Gameflow.GameSpeed.Pause;
            }
            catch (Exception) { return false; }
        }

        public override void Simulate()
        {
            int liveSince = 0;
            while (sInstance == this)
            {
                int now = System.Environment.TickCount;
                sBeat = now;
                if (!Live()) liveSince = 0;
                else if (liveSince == 0) liveSince = now == 0 ? 1 : now;
                else if (unchecked(now - liveSince) >= kLiveMs)
                {
                    try { Instantiator.Fallback(); } catch (Exception e) { AtlasNative.Say("atlas: world load: fallback threw " + e.GetType().Name + ": " + e.Message); }
                    break;
                }
                Simulator.Sleep(30);
            }
            if (sInstance == this) sInstance = null;
            Simulator.DestroyObject(ObjectId);
        }
    }

    // Runs the queued command and serves the file-drop command on the sim thread, inside a script task (the context
    // EA's own save and load script calls run in). Not started when the native half is absent or off.
    public class PollTask : Task
    {
        static PollTask sInstance;
        bool mRunning = true;

        // Why the last Start did not start the task, null once it runs: read back by the harness (PagedLots.State "taskWhy").
        public static string Why = "not asked yet (world load finished has not run Start)";

        public static void Start()
        {
            Halt();
            Why = "waiting for groups p1 and born (docs/031 §16.2)";
            if (!AtlasNative.Decided("p1", AtlasNative.kP1, Start) || !AtlasNative.Decided("born", AtlasNative.kBorn, Start)) return; // not known yet (docs/031 §16.2)
            Why = "p1 off: " + AtlasNative.Missing(AtlasNative.kP1);
            if (!AtlasNative.Has(AtlasNative.kP1)) return; // never call a missing internal call (AtlasNative.cs)
            string v = null;
            try { if (Native.Version() <= 0) v = "native probe version " + Native.Version(); } catch (Exception e) { v = "Native.Version threw " + e.GetType().Name; }
            if (v != null) { Why = v; AtlasNative.Say("p1: poll task not started: " + v); return; }
            sInstance = new PollTask();
            Simulator.AddObject(sInstance);
            Why = null;
            string e1 = ReadyCore.Guard("HookSave", delegate { PagedLots.HookSave(); }), e2 = ReadyCore.Guard("Born.WorldLoaded", delegate { Born.WorldLoaded(); });
            if (e1 != null) PagedLots.Say("p1: " + e1);
            if (e2 != null) PagedLots.Say("p1: " + e2);
            PagedLots.Say("p1: script half ready (" + PagedLots.kScriptBuild + "), native probe version " + Native.Version());
        }

        public static void Halt()
        {
            if (sInstance != null) { sInstance.mRunning = false; sInstance = null; }
        }

        public static bool Running { get { return sInstance != null; } }

        public override void Simulate()
        {
            int n = 0;
            while (mRunning)
            {
                try
                {
                    PagedLots.RunQueued();
                    if (n % 300 == 0) Oop.NoticeIfNeeded(); // a host loss in play
                    Born.Tick();                               // paced on Native.Micros inside; Edit Town and build mode at once
                    if (++n % 3 == 0)
                    {
                        int cmd = Native.Poll();
                        if (cmd != 0) PagedLots.Run(cmd, Native.PollArg());
                    }
                }
                catch (Exception e) { PagedLots.Say("p1: RESULT FAIL command threw " + e.GetType().Name + ": " + e.Message); }
                Simulator.Sleep(10);
            }
            Simulator.DestroyObject(ObjectId);
        }
    }

    // Boundary token (docs/007 §3): stands in EA's writer for an object that must stay outside the page. EA writes it
    // as a record of type 20 through our marshaler, and at page-in the marshaler hands back the live object.
    [Persistable]
    [PersistableGroup(MarshalerType = typeof(PageMarshaler))]
    public class PageToken : IPersistGroupAffinity
    {
        public const int kObject = 1, kStatic = 2, kStaticKey = 3, kDescription = 4, kHousehold = 5;
        static readonly object sGroup = new object(); // never added to a writer, so EA takes the marshaler path
        [Persistable(false)] public int Kind;
        [Persistable(false)] public ulong Id;
        [Persistable(false)] public string Type, Field, Key;
        public object PersistGroup { get { return sGroup; } }
    }

    public class PageMarshaler : IPersistGroupMarshaler
    {
        public static int sRead, sUnresolved;
        public static string sFirstUnresolved;

        public void Write(object obj, object objectGroup, FastStreamWriter writer, IPersistWriter persistWriter)
        {
            PageToken t = (PageToken)obj;
            writer.Write(t.Kind);
            writer.Write(t.Id);
            writer.Write(t.Type ?? "");
            writer.Write(t.Field ?? "");
            writer.Write(t.Key ?? "");
        }

        public object Read(FastStreamReader reader, IPersistReader persistReader)
        {
            int kind = reader.ReadInt32();
            ulong id = reader.ReadUInt64();
            string type = reader.ReadString(), field = reader.ReadString(), key = reader.ReadString();
            object o = null;
            try { o = Resolve(kind, id, type, field, key); } catch (Exception) { }
            sRead++;
            if (o == null && sUnresolved++ == 0) sFirstUnresolved = kind + ":" + id + ":" + type + "." + field + ":" + key;
            return o;
        }

        public void Register(object obj) { }

        static object Resolve(int kind, ulong id, string type, string field, string key)
        {
            switch (kind)
            {
                case PageToken.kObject:
                    IScriptProxy p = Simulator.GetProxy(new ObjectGuid(id));
                    return p == null ? null : p.Target;
                case PageToken.kDescription:
                    return SimDescription.Find(id);
                case PageToken.kHousehold:
                    foreach (Household h in Household.sHouseholdList) if (h.HouseholdId == id) return h;
                    return null;
                case PageToken.kStatic:
                case PageToken.kStaticKey:
                    Type t = PagedLots.FindType(type);
                    FieldInfo f = t == null ? null : t.GetField(field, BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly);
                    object v = f == null ? null : f.GetValue(null);
                    if (kind == PageToken.kStatic || v == null) return v;
                    IDictionary d = v as IDictionary;
                    return d != null && d.Contains(key) ? d[key] : null;
            }
            return null;
        }
    }

    public static class PagedLots
    {
        public const string kScriptBuild = "loadA-4"; // read back by the harness (atlas.log "script half ready")
        public const int kCmdInspect = 1, kCmdOut = 2, kCmdDrop = 3, kCmdIn = 4, kCmdVerify = 5, kCmdRun = 6, kCmdStatus = 7, kCmdClean = 8, kCmdLoadA = 9;
        static readonly string[] kWords = { "", "inspect", "out", "drop", "in", "verify", "run", "status", "clean", "loadA" };
        static readonly string[] kPicks = { "same", "small", "median", "dense" };
        static readonly string[] kGameplay = { "Sims3GameplaySystems", "Sims3GameplayObjects", "Sims3StoreObjects" };
        // stages: 0 none, 1 page written, 2 lot dropped, 3 paged in, 4 paged in and the world was left since
        const int kNone = 0, kWritten = 1, kDropped = 2, kIn = 3, kInReloaded = 4;

        static ulong sLot;              // lot of the last page-out
        static int sStage;
        static bool sDamaged;           // sticky for the process: the world or EA's save state is not trustworthy
        static bool sCritical;          // inside a native step that must not be left by an exception
        static List<string> sBefore;    // sorted "id:class" lines before page-out
        static Dictionary<object, PageToken> sStatics; // live static object -> token, built once
        static string sQueued, sResult, sCommand; // harness command waiting for the task; its result line
        static bool sBusy;
        static FieldInfo sExitSlot;
        static int sPick;               // how "out" without a lot id chooses: 0 farthest, 1 small, 2 median, 3 dense

        public static void Say(string line)
        {
            if (AtlasNative.Has(AtlasNative.kP1)) { try { Native.Log(line); } catch (Exception) { } }
        }

        // The world is gone: nothing of this session's lot state holds any more. A paged-in lot may still be verified
        // against the page header after a reload (stage 4); a page that was out when the world closed is abandoned.
        public static void WorldQuit()
        {
            try { OwnReader.End(sLot, -2); } catch (Exception) { } // asks Has(kReader) itself
            if (AtlasNative.Has(AtlasNative.kP1)) try { if (Native.LoadAAbort() != 0) Say("atlas:loadA world-quit lot=0x" + sLot.ToString("X16") + " loader A was in flight; parked proxies released"); } catch (Exception) { }
            if (sStage == kWritten || sStage == kDropped) { Say("p1: world quit with a page out (stage " + sStage + "); the page is abandoned"); sStage = kNone; sLot = 0; }
            else if (sStage == kIn) sStage = kInReloaded;
            // docs/031 §7: the statics map holds strong refs to the world's objects; rebuilt on the next page-out (BuildStatics)
            if (sStatics != null) Say("p1: world quit, statics map dropped (" + sStatics.Count + " entries)");
            sStatics = null; sBefore = null; sQueued = null; sBusy = false;
            Born.WorldQuit();
        }

        // ---- entry points ----

        // For people: runs now, returns the result line, throws when the result is not PASS.
        // "inspect", "out <lot|auto>", "drop", "in", "verify", "run <lot|auto>", "status", "clean", "loadA [same|<lot>]"; lot id decimal, 0x hex, or "same" (the last paged lot).
        public static string Command(string text)
        {
            string r = Parse(text);
            if (!r.StartsWith("p1: RESULT PASS")) throw new InvalidOperationException(r);
            return r;
        }

        // For the harness (ts3agent reflect_call): Start queues the command for the probe's own task and returns at
        // once, State is polled. A walk over script objects can take longer than one agent call may.
        public static string Start(string text)
        {
            if (sBusy || sQueued != null) throw new InvalidOperationException("p1: a command is still running");
            string missing = AtlasNative.Missing(AtlasNative.kP1);
            if (missing != null) { AtlasNative.Say("p1: RESULT REFUSED " + missing); throw new InvalidOperationException("p1: RESULT REFUSED " + missing); }
            if (Native.Version() <= 0) throw new InvalidOperationException("p1: native probe off");
            sResult = null; sQueued = sCommand = text ?? "";
            return "queued";
        }

        public static Dictionary<string, object> State()
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            bool busy = sBusy || sQueued != null, pass = !busy && sResult != null && sResult.StartsWith("p1: RESULT PASS");
            r["busy"] = busy; r["pass"] = pass; r["failed"] = !busy && sResult != null && !pass;
            r["result"] = sResult ?? ""; r["command"] = sCommand ?? ""; r["stage"] = sStage; r["damaged"] = sDamaged;
            r["native"] = AtlasNative.Has(AtlasNative.kP1); // the harness waits for true before its first Start (never calls a missing call)
            r["task"] = PollTask.Running; // false: Start only queues; nothing runs the command until the poll task starts (docs/052 §4)
            r["taskWhy"] = PollTask.Why ?? ""; // why not, "" once it runs, "started by fallback (...)" (docs/052 §4.1)
            r["pkg"] = BuildId.Pkg;
            if (!PollTask.Running) try { StartWatch.Arm(false); } catch (Exception) { } // a third arm point for the second start path
            return r;
        }

        public static void RunQueued()
        {
            string text = sQueued;
            if (text == null) return;
            sBusy = true; sQueued = null;
            try { sResult = Parse(text); }
            catch (Exception e) { sResult = "p1: RESULT FAIL " + e.GetType().Name + ": " + e.Message; Say(sResult); }
            finally { sBusy = false; }
        }

        static string Parse(string text)
        {
            string[] w = (text ?? "").Trim().Split(' ');
            if (w[0] == "born") { string b = Born.Command(w); Say(b); return b; }
            int cmd = Array.IndexOf(kWords, w[0]);
            ulong arg = 0;
            int pick = w.Length > 1 ? Array.IndexOf(kPicks, w[1]) : -1; // same, small, median, dense
            if (pick >= 0) arg = ulong.MaxValue - (ulong)pick;
            else if (w.Length > 1 && w[1] != "auto")
            {
                bool hex = w[1].StartsWith("0x") || w[1].StartsWith("0X");
                if (!ulong.TryParse(hex ? w[1].Substring(2) : w[1], hex ? System.Globalization.NumberStyles.HexNumber : System.Globalization.NumberStyles.None, null, out arg)) cmd = -1;
            }
            if (cmd <= 0) return "p1: RESULT FAIL unknown command '" + text + "'";
            return Run(cmd, arg);
        }

        public static string Run(int cmd, ulong arg)
        {
            string r;
            try
            {
                string missing = AtlasNative.Missing(AtlasNative.kP1);
                if (missing != null) { AtlasNative.Say("p1: RESULT REFUSED " + missing); return "p1: RESULT REFUSED " + missing; }
                if (Native.Version() <= 0) return "p1: RESULT REFUSED native probe off";
                sPick = 0;
                if (arg == ulong.MaxValue) { arg = sLot; if (arg == 0) { Say("p1: RESULT REFUSED no last paged lot for 'same'"); return "p1: RESULT REFUSED no last paged lot for 'same'"; } }
                else if (arg > ulong.MaxValue - 4) { sPick = (int)(ulong.MaxValue - arg); arg = 0; } // 1 small, 2 median, 3 dense
                if (sDamaged && cmd != kCmdStatus) r = "REFUSED session damaged by an earlier step: do not save, restart the game";
                else switch (cmd)
                {
                    case kCmdInspect: r = Inspect(); break;
                    case kCmdOut: r = Out(arg); break;
                    case kCmdDrop: r = Drop(); break;
                    case kCmdIn: r = In(); break;
                    case kCmdVerify: r = Verify(); break;
                    case kCmdClean: r = Clean(); break;
                    case kCmdStatus: r = (sDamaged ? "FAIL" : "PASS") + " status stage " + sStage + " lot 0x" + sLot.ToString("X16") + (sDamaged ? " damaged" : "") + " loadA state " + Native.LoadAStatus() + " path " + Native.LoadAPath()
                        + " statics " + (sStatics == null ? 0 : sStatics.Count) + " before " + (sBefore == null ? 0 : sBefore.Count); break;
                    case kCmdLoadA: r = LoadA(arg); break;
                    case kCmdRun:
                        r = Out(arg);
                        if (r.StartsWith("PASS")) r = Drop();
                        if (r.StartsWith("PASS")) r = In();
                        if (r.StartsWith("PASS")) r = Verify();
                        break;
                    default: r = "FAIL unknown command code " + cmd; break;
                }
            }
            catch (MissingMethodException) { return "p1: RESULT REFUSED native probe absent"; }
            catch (Exception e)
            {
                if (sCritical) Damage("exception out of a native step");
                r = "FAIL " + e.GetType().Name + ": " + e.Message + " at " + FirstFrame(e);
            }
            sCritical = false;
            r = "p1: RESULT " + r;
            Say(r);
            return r;
        }

        internal static void Damage(string why)
        {
            sDamaged = true;
            Say("p1: DAMAGED (" + why + "): every later command is refused. Do not save this session; restart the game.");
            Rings.SaveBlock(0, why); // [PagedLots] SaveGuard=1 refuses every later normal save of this session
        }

        static string FirstFrame(Exception e)
        {
            string s = e.StackTrace ?? "";
            int n = s.IndexOf('\n');
            return (n > 0 ? s.Substring(0, n) : s).Trim();
        }

        // ---- walking script objects ----

        class ByReference : IEqualityComparer<object>
        {
            bool IEqualityComparer<object>.Equals(object a, object b) { return ReferenceEquals(a, b); }
            int IEqualityComparer<object>.GetHashCode(object o) { return RuntimeHelpers.GetHashCode(o); }
        }

        static bool Leaf(object v)
        {
            return v == null || v is string || v is Type || v is Delegate || v is MemberInfo || v.GetType().IsPrimitive || v.GetType().IsEnum;
        }

        // the objects an object refers to: array elements, or instance fields up the class chain
        static void Children(object o, List<object> into)
        {
            into.Clear();
            Array arr = o as Array;
            if (arr != null)
            {
                if (arr.Rank != 1 || arr.GetType().GetElementType().IsPrimitive) return;
                foreach (object x in arr) if (!Leaf(x)) into.Add(x);
                return;
            }
            for (Type t = o.GetType(); t != null && t != typeof(object); t = t.BaseType)
                foreach (FieldInfo f in t.GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
                {
                    Type ft = f.FieldType;
                    if (ft.IsPrimitive || ft.IsEnum || ft == typeof(string) || ft.IsPointer) continue;
                    object v = null;
                    try { v = f.GetValue(o); } catch (Exception) { }
                    if (!Leaf(v)) into.Add(v);
                }
        }

        // The lots reached from a set of roots (bounded). A game object that is not a root is noted with its lot and
        // not walked; lots, and descriptions and households that are not roots, are not walked either, so the walk
        // stays with the roots' own state. complete = false when the node cap stopped it.
        static bool Reach(List<object> roots, int maxDepth, int cap, bool lotObjects, Dictionary<object, bool> lots)
        {
            Dictionary<object, bool> seen = new Dictionary<object, bool>(new ByReference());
            Queue<KeyValuePair<object, int>> q = new Queue<KeyValuePair<object, int>>();
            foreach (object r in roots) if (r != null && !seen.ContainsKey(r)) { seen[r] = true; q.Enqueue(new KeyValuePair<object, int>(r, 0)); }
            List<object> kids = new List<object>();
            int nodes = 0;
            while (q.Count > 0)
            {
                if (++nodes > cap) return false;
                KeyValuePair<object, int> e = q.Dequeue();
                if (e.Key is Lot && e.Value > 0) { if (lotObjects) lots[e.Key] = true; continue; }
                if (e.Value > 0)
                {
                    GameObject g = e.Key as GameObject;
                    if (g != null)
                    {
                        Lot l = null;
                        try { if (!g.HasBeenDestroyed) l = g.LotCurrent; } catch (Exception) { }
                        if (l != null) lots[l] = true;
                        continue;
                    }
                    if (e.Key is SimDescription || e.Key is Household) continue;
                }
                if (e.Value >= maxDepth) continue;
                Children(e.Key, kids);
                foreach (object v in kids)
                {
                    if (v.GetType().IsValueType) { q.Enqueue(new KeyValuePair<object, int>(v, e.Value + 1)); continue; } // boxed struct: its fields
                    if (seen.ContainsKey(v)) continue;
                    seen[v] = true;
                    q.Enqueue(new KeyValuePair<object, int>(v, e.Value + 1));
                }
            }
            return true;
        }

        // ---- which lot ----

        // What one command knows about Sims, built once per command.
        internal class Scope
        {
            public Sim Active; public Household Hh; public float Far;
            public Dictionary<object, bool> HouseLots = new Dictionary<object, bool>(new ByReference());   // lots holding anything the household refers to
            public Dictionary<object, bool> RouteLots = new Dictionary<object, bool>(new ByReference());   // lots routing Sims refer to
            public bool HouseComplete, RouteComplete = true;
            public List<Sim> Sims = new List<Sim>(), Routing = new List<Sim>();
        }

        internal static Scope BuildScope()
        {
            Scope s = new Scope();
            s.Active = Sim.ActiveActor; s.Hh = Household.ActiveHousehold; s.Far = AtlasNative.Has(AtlasNative.kP1) ? Native.FarM() : 0f;
            foreach (Sim sim in Sims3.Gameplay.Queries.GetObjects<Sim>()) if (sim != null && !sim.HasBeenDestroyed) s.Sims.Add(sim);
            if (s.Active == null || s.Hh == null) return s;
            // everything reachable from the household: owned vehicles and boats, placed and carried objects, career, gig
            // and opportunity targets, every participant of a queued interaction
            List<object> roots = new List<object>();
            roots.Add(s.Hh);
            foreach (Sim sim in s.Hh.AllActors) if (sim != null) roots.Add(sim);
            foreach (SimDescription d in s.Hh.AllSimDescriptions) if (d != null) roots.Add(d);
            s.HouseComplete = Reach(roots, 6, 60000, false, s.HouseLots);
            // a routing Sim's queue and routing state: the lots it is going to or through as far as script state names them
            foreach (Sim sim in s.Sims)
            {
                SimRoutingComponent rc = sim.SimRoutingComponent;
                if (rc == null || !rc.IsRouting) continue;
                s.Routing.Add(sim);
                List<object> r = new List<object>();
                r.Add(rc); if (sim.InteractionQueue != null) r.Add(sim.InteractionQueue);
                if (!Reach(r, 5, 5000, true, s.RouteLots)) s.RouteComplete = false;
            }
            return s;
        }

        // null = the lot may be paged; else the reason it is refused. Any doubt or exception refuses.
        internal static string Refusal(Lot lot, Scope s)
        {
            if (!AtlasNative.Has(AtlasNative.kP1)) return "p1 internal calls not registered"; // never call a missing internal call (icall-guard-check)
            try
            {
                if (lot == null) return "no such lot";
                if (lot.IsWorldLot) return "world lot";
                if (s.Active == null || s.Hh == null) return "active household unknown";
                if (lot == LotManager.ActiveLot || lot == LotManager.ActiveLotPending) return "active lot";
                if (lot.Household == s.Hh || s.Hh.LotHome == lot) return "household home lot";
                if (lot.Household != null) return "a household lives here (probe pages unoccupied and community lots only)";
                foreach (Sims3.UI.IPropertyData p in s.Hh.RealEstateManager.AllProperties) if (p.LotId == lot.LotId) return "household property";
                if (lot.IsHouseboatLot()) return "pinned: houseboat";
                if (lot.GetSimsCount() != 0) return "a Sim is on the lot";
                if (!s.HouseComplete) return "household reference walk incomplete (unknown scope)";
                if (s.HouseLots.ContainsKey(lot)) return "the household refers to an object on the lot";
                foreach (Sim sim in s.Hh.AllActors) if (sim != null && (Dist(sim.Position, lot) < s.Far || HouseboatGuard.Near(sim, lot, s.Far))) return "nearer than " + s.Far + " m to a household Sim";
                if (Dist(CameraController.GetTarget(), lot) < s.Far) return "nearer than " + s.Far + " m to the camera";
                foreach (Sim sim in s.Sims)
                {
                    string why = SimRefers(sim, lot);
                    if (why != null) return "Sim reference: " + why;
                }
                // routing: only Sims going to or through this lot block it
                if (s.RouteLots.ContainsKey(lot)) return "a routing Sim refers to the lot";
                foreach (Sim sim in s.Routing) if (Dist(sim.Position, lot) < s.Far || HouseboatGuard.Near(sim, lot, s.Far)) return "a Sim is routing within " + s.Far + " m";
                if (!s.RouteComplete && s.Routing.Count > 0) return "routing reference walk incomplete (unknown scope)";
                List<ulong> ids = new List<ulong>();
                int n = Native.LotCount(lot.LotId);
                if (n < 0) return "native lot not found";
                if (n == 0) return "no objects";
                for (int i = 0; i < n; i++) ids.Add(Native.LotObject(lot.LotId, i));
                return ObjectsRefusal(lot, ids);
            }
            catch (MissingMethodException) { throw; }
            catch (Exception e) { return "check threw " + e.GetType().Name + " (unknown scope)"; }
        }

        // Every object the native lot vector holds, one by one: this is the set the drop destroys.
        static string ObjectsRefusal(Lot lot, List<ulong> ids)
        {
            foreach (ulong id in ids)
            {
                string at = "object " + id.ToString("X16") + ": ";
                IScriptProxy p = Simulator.GetProxy(new ObjectGuid(id));
                if (p == null) return at + "no script proxy (unknown scope)";
                GameObject g = p.Target as GameObject;
                if (g == null) return at + "not a game object (" + (p.Target == null ? "null" : p.Target.GetType().FullName) + ")";
                if (g is Sim) return at + "a Sim";
                if (g is RabbitHole) return "pinned: rabbit hole";
                if (g is IUrnstone) return "pinned: urnstone";
                if (Array.IndexOf(kGameplay, g.GetType().Assembly.GetName().Name) < 0) return at + "class of unknown scope (" + g.GetType().FullName + ")";
                if (g.HasBeenDestroyed) return at + "already destroyed";
                if (g.LotCurrent != lot) return at + "its current lot is another lot";
                if (g.InUse) return at + "in use";
                int hops = 0;
                for (IGameObject q = g.Parent; q != null; q = q.Parent)
                {
                    if (q is Sim) return at + "held by a Sim";
                    if (++hops > 32) return at + "parent chain too long (unknown scope)";
                }
                if (g.ItemComp != null && g.ItemComp.InventoryParent != null && g.ItemComp.InventoryParent.Owner is Sim) return at + "in a Sim's inventory";
            }
            return null;
        }

        // distance from a point to the lot: with [PagedLots] LotRect=1 (docs/058 G-666) to the nearest point of the lot
        // rectangle (lot.Corners, 0 inside), else to lot.Position (the corner it grows from, I-058-2); FarM is at least 150 m.
        // The rectangle is never farther than its own corner, so every "nearer than FarM" refusal (household, camera,
        // routing Sims) only gets stricter; Born and Predict ask the same function. No corners: the old point.
        internal static float Dist(Vector3 p, Lot lot)
        {
            if (LotRectOn())
            {
                float[] xs = new float[4], zs = new float[4]; bool ok = false;
                try { Corners k = lot.Corners; if (k != null) { for (int i = 0; i < 4; i++) { Vector3 q = k[i]; xs[i] = q.x; zs[i] = q.z; } ok = true; } } catch (Exception) { ok = false; }
                if (ok) return LotFootprint.RectDist(xs, zs, p.x, p.z);
            }
            Vector3 c = lot.Position;
            float dx = p.x - c.x, dz = p.z - c.z;
            return (float)Math.Sqrt(dx * dx + dz * dz);
        }

        // [PagedLots] LotRect, read once from atlas.asi (P1's internal call group; absent = 0)
        static int sLotRect = -1;
        static bool LotRectOn()
        {
            if (sLotRect < 0) { try { sLotRect = ReadLotRect() == 1 ? 1 : 0; } catch (Exception) { sLotRect = 0; } }
            return sLotRect == 1;
        }
        static int ReadLotRect() { return AtlasNative.Has(AtlasNative.kP1) ? Native.LotRect() : 0; }   // own method: an unbound call fails here, inside the try

        static bool On(object o, Lot lot)
        {
            if (o == lot) return true;
            GameObject g = o as GameObject;
            return g != null && !g.HasBeenDestroyed && g.LotCurrent == lot;
        }

        // docs/016 §5 per Sim; routing is judged in Refusal from the Scope.
        static string SimRefers(Sim s, Lot lot)
        {
            if (s.LotCurrent == lot) return "on the lot";
            if (s.LotHome == lot) return "home lot";
            SimRoutingComponent rc = s.SimRoutingComponent;
            if (rc == null) return "no routing component (unknown scope)";
            if (sExitSlot == null) sExitSlot = typeof(SimRoutingComponent).GetField("RouteCurrentObject", BindingFlags.Instance | BindingFlags.NonPublic);
            IScriptProxy ex = sExitSlot == null ? null : sExitSlot.GetValue(rc) as IScriptProxy;
            if (ex != null && On(ex.Target, lot)) return "exit slot";
            if (s.Posture != null && On(s.Posture.Container, lot)) return "posture container";
            if (s.InteractionQueue != null)
                foreach (InteractionInstance i in s.InteractionQueue.InteractionList)
                    if (i != null && On(i.Target, lot)) return "queued interaction";
            return null;
        }

        // live rebase P2 (Rebase.cs): the lot whose page is out and dropped, else 0; its Lot object stays in the world
        public static ulong DroppedLot() { return sStage == kDropped ? sLot : 0; }
        public static Lot FindLot(ulong id) { return Find(id); }

        internal static Lot Find(ulong id)
        {
            foreach (Lot l in LotManager.AllLots) if (l.LotId == id) return l;
            return null;
        }

        static string Inspect()
        {
            if (!AtlasNative.Has(AtlasNative.kP1)) return "REFUSED " + AtlasNative.Missing(AtlasNative.kP1); // never call a missing internal call (icall-guard-check)
            int native = Native.Inspect();
            Scope s = BuildScope();
            Say("p1 inspect: Sims " + s.Sims.Count + ", routing " + s.Routing.Count + ", household walk " + (s.HouseComplete ? "complete" : "INCOMPLETE") + " reaching " + s.HouseLots.Count + " lots, routing walk " + (s.RouteComplete ? "complete" : "INCOMPLETE") + " reaching " + s.RouteLots.Count + " lots");
            int ok = 0, all = 0;
            Lot best = null; float bestD = -1;
            Vector3 cam = CameraController.GetTarget();
            foreach (Lot l in LotManager.AllLots)
            {
                all++;
                string why = Refusal(l, s);
                float d = Dist(cam, l);
                Say("p1 lot 0x" + l.LotId.ToString("X16") + " '" + l.Name + "' objects " + Native.LotCount(l.LotId) + " dist " + (int)d + " m: " + (why ?? "pageable"));
                if (why == null) { ok++; if (d > bestD) { bestD = d; best = l; } }
            }
            return (native == 0 ? "PASS" : "FAIL native inspect " + native + ",") + " inspect lots " + all + " pageable " + ok + " auto 0x" + (best == null ? 0UL : best.LotId).ToString("X16");
        }

        // By object count among the pageable lots (docs/023 §6): the lot nearest the 10th percentile, the median, the largest.
        static Lot ByCount(Scope s, int pick)
        {
            List<KeyValuePair<int, Lot>> ok = new List<KeyValuePair<int, Lot>>();
            foreach (Lot l in LotManager.AllLots) if (Refusal(l, s) == null) ok.Add(new KeyValuePair<int, Lot>(Native.LotCount(l.LotId), l));
            if (ok.Count == 0) return null;
            ok.Sort(delegate(KeyValuePair<int, Lot> a, KeyValuePair<int, Lot> b) { return a.Key.CompareTo(b.Key); });
            int at = pick == 1 ? ok.Count / 10 : pick == 2 ? ok.Count / 2 : ok.Count - 1;
            Say("p1 pick: " + kPicks[pick] + " = lot 0x" + ok[at].Value.LotId.ToString("X16") + " with " + ok[at].Key + " objects (pageable lots " + ok.Count + ", " + ok[0].Key + " to " + ok[ok.Count - 1].Key + " objects)");
            return ok[at].Value;
        }

        static Lot Auto(Scope s)
        {
            if (sPick > 0) return ByCount(s, sPick);
            Lot best = null; float bestD = -1;
            Vector3 cam = CameraController.GetTarget();
            foreach (Lot l in LotManager.AllLots)
            {
                float d = Dist(cam, l);
                if (d > bestD && Refusal(l, s) == null) { bestD = d; best = l; }
            }
            return best;
        }

        // ---- census ----

        internal static List<string> Census(ulong lotId, List<ulong> ids)
        {
            List<string> lines = new List<string>();
            int n = Native.LotCount(lotId);
            for (int i = 0; i < n; i++)
            {
                ulong id = Native.LotObject(lotId, i);
                IScriptProxy p = Simulator.GetProxy(new ObjectGuid(id));
                object t = p == null ? null : p.Target;
                lines.Add(id.ToString("X16") + ":" + (t == null ? "<no script>" : t.GetType().FullName));
                if (ids != null) ids.Add(id);
            }
            lines.Sort(string.CompareOrdinal);
            return lines;
        }

        internal static uint Hash(List<string> lines)
        {
            uint h = 2166136261; // FNV-1a over the sorted lines, '\n' between
            foreach (string s in lines)
            {
                foreach (char c in s) { h ^= (byte)c; h *= 16777619; }
                h ^= 10; h *= 16777619;
            }
            return h;
        }

        // ---- page-out ----

        static string Out(ulong lotId)
        {
            if (sStage == kWritten || sStage == kDropped) return "REFUSED a page of lot 0x" + sLot.ToString("X16") + " is out (stage " + sStage + "), run 'in' first";
            Scope scope = BuildScope();
            Lot lot = lotId == 0 ? Auto(scope) : Find(lotId);
            if (lotId == 0 && lot == null) return "REFUSED no pageable lot in this world right now";
            string why = Refusal(lot, scope);
            if (why != null) return "REFUSED lot 0x" + lotId.ToString("X16") + ": " + why;
            List<string> before = Census(lot.LotId, null);
            string saveId = null;
            try { using (LoadSaveFileInfo info = LoadSaveManager.GetCurrentSaveGameInfo()) saveId = info != null ? info.ID : null; } catch (Exception) { }
            // docs/021: EA keeps trees and large objects of an inactive lot in the scene; they are in this census and go with the drop
            int flora = 0;
            foreach (string line in before) if (line.IndexOf(".Plants.") >= 0 || line.IndexOf("Tree") >= 0) flora++;
            Say("p1 out: " + flora + " of " + before.Count + " objects have a plant or tree class");
            Native.Mem("before out");
            Native.Imposter(lot.LotId, 0);
            sCritical = true;
            int rc = Native.OutBegin(lot.LotId, saveId ?? "", GameUtils.GetCurrentWorld().ToString(), LoadSaveManager.GetCurrentGameGuid(), Simulator.TicksElapsed());
            if (rc == -99) { Damage("native fault in page-out begin"); return "FAIL page-out begin fault"; }
            if (rc != 0) { sCritical = false; return (rc > -9 ? "REFUSED" : "FAIL") + " page-out begin " + rc + " (lot untouched)"; }
            string seeded;
            try { seeded = Seed(lot); }
            catch (Exception e) { seeded = "seed threw " + e.GetType().Name + ": " + e.Message; }
            // the cycle is open: it must be ended whatever the seeding did, so the write always runs
            rc = Native.OutWrite(before.Count, Hash(before));
            sCritical = false;
            Say("p1 out: lot 0x" + lot.LotId.ToString("X16") + " '" + lot.Name + "' objects " + before.Count + " census 0x" + Hash(before).ToString("X8") + ", tokens " + seeded);
            if (rc == -20 || rc == -99) { Damage(rc == -20 ? "EA's script save cycle did not end" : "native fault in page-out"); return "FAIL page-out write " + rc; }
            if (rc != 0) return "FAIL page-out write " + rc + " (lot untouched)";
            if (seeded.StartsWith("seed threw")) return "FAIL " + seeded + " (page written without tokens, lot untouched)";
            sLot = lot.LotId; sBefore = before; sStage = kWritten;
            return "PASS out lot 0x" + sLot.ToString("X16") + " objects " + before.Count;
        }

        public static Type FindType(string fullName)
        {
            foreach (Assembly a in AppDomain.CurrentDomain.GetAssemblies())
            {
                Type t = a.GetType(fullName);
                if (t != null) return t;
            }
            return null;
        }

        // The docs/013 static list (docs/016 §2): a field of one of these types holds an object every referrer shares.
        static bool StaticType(Type t)
        {
            if (t.IsArray) { string e = t.GetElementType().Name; return e == "Slot" || e == "SitDirection"; }
            if (t.Name == "ReactionBroadcasterParams") return true;
            return t.IsNested && (t.Name == "Tuning" || t.Name == "Definition");
        }

        static void BuildStatics()
        {
            sStatics = new Dictionary<object, PageToken>(new ByReference());
            int types = 0;
            foreach (Assembly a in AppDomain.CurrentDomain.GetAssemblies())
            {
                if (Array.IndexOf(kGameplay, a.GetName().Name) < 0) continue;
                foreach (Type t in a.GetTypes())
                {
                    if (t.ContainsGenericParameters) continue;
                    foreach (FieldInfo f in t.GetFields(BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
                    {
                        if (f.IsLiteral || !StaticType(f.FieldType)) continue;
                        object v = null;
                        try { v = f.GetValue(null); } catch (Exception) { }
                        if (v == null || sStatics.ContainsKey(v)) continue;
                        PageToken k = new PageToken(); k.Kind = PageToken.kStatic; k.Type = t.FullName; k.Field = f.Name;
                        sStatics.Add(v, k);
                    }
                    types++;
                }
            }
            // by key: plant definitions (static dictionary by plant name, docs/016 §2)
            Type pd = FindType("Sims3.Gameplay.Objects.Gardening.PlantDefinition");
            FieldInfo pf = pd == null ? null : pd.GetField("mDictionary", BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic);
            IDictionary dict = pf == null ? null : pf.GetValue(null) as IDictionary;
            if (dict != null)
                foreach (DictionaryEntry e in dict)
                {
                    if (e.Value == null || sStatics.ContainsKey(e.Value)) continue;
                    PageToken k = new PageToken(); k.Kind = PageToken.kStaticKey; k.Type = pd.FullName; k.Field = "mDictionary"; k.Key = (string)e.Key;
                    sStatics.Add(e.Value, k);
                }
            Say("p1 statics: " + sStatics.Count + " live static objects from " + types + " types, plant dictionary " + (dict == null ? "not found" : dict.Count.ToString()));
        }

        // Seeds EA's current writer: each outside object is mapped to the stream index of its token, so the writer
        // emits the token wherever the object is referenced (the writer looks its visited table up first).
        // shortcut: every outside object gets a token record whether the lot refers to it or not (tens of thousands of
        // small records in the page); P2 makes this lazy or prunes unreferenced tokens.
        // ScriptCore.ReferenceHashtable.Add(object, int): the writer's visited table. The type is internal, so it is bound once
        // per Seed as a delegate. Never MethodInfo.Invoke: ts3fixes swaps this method (RefTable.cs, fastreftable's hooks are in
        // whether the switch is on or off) and Mono's invoke then throws TargetException "Unable to invoke an invalid target"
        // (EA 1.69 in-game 2026-11-27); a delegate call runs the swapped body like EA's own callers (ts3fixes docs/508).
        // The swap also makes Add's DeclaringType read as ts3fixes' hook class: SeedBindCore.AddShape accepts EA's class or
        // that one hook only. ContainsKey (not swapped) proves the first entry landed in the real table before the rest go in.
        delegate void VisitedAdd(object obj, int index);

        static string Seed(Lot lot)
        {
            Type lsm = typeof(ScriptCore.LoadSaveManager);
            FieldInfo wf = lsm.GetField("mObjectGroupWriter", BindingFlags.Static | BindingFlags.NonPublic);
            ScriptCore.PersistWriter writer = wf == null ? null : wf.GetValue(null) as ScriptCore.PersistWriter;
            if (writer == null) throw new InvalidOperationException("no current writer (mObjectGroupWriter " + (wf == null ? "not found" : "null or not a PersistWriter") + ")");
            FieldInfo vf = typeof(ScriptCore.PersistWriter).GetField("mVisited", BindingFlags.Instance | BindingFlags.NonPublic);
            object visited = vf == null ? null : vf.GetValue(writer);
            MethodInfo addM = vf == null ? null : vf.FieldType.GetMethod("Add", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic, null, new Type[] { typeof(object), typeof(int) }, null); // swap-safe: bound as VisitedAdd, never invoked
            MethodInfo containsM = vf == null ? null : vf.FieldType.GetMethod("ContainsKey", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic, null, new Type[] { typeof(object) }, null);
            string why = SeedBindCore.AddShape(vf == null ? null : vf.FieldType, visited == null ? null : visited.GetType(), addM == null ? null : addM.DeclaringType);
            if (why == null && containsM == null) why = "ContainsKey(object) not found";
            if (why != null) throw new InvalidOperationException("writer shape changed: " + why);
            VisitedAdd add = (VisitedAdd)Delegate.CreateDelegate(typeof(VisitedAdd), visited, addM);
            bool proved = false;
            if (sStatics == null) BuildStatics();
            int objects = 0, sims = 0, descs = 0, hhs = 0, statics = 0;
            foreach (GameObject o in Sims3.Gameplay.Queries.GetObjects<GameObject>())
            {
                if (o == null || o.HasBeenDestroyed || o.LotCurrent == lot && !(o is Sim)) continue; // the lot's own objects are the page
                PageToken k = new PageToken(); k.Kind = PageToken.kObject; k.Id = o.ObjectId.Value;
                Put(writer, add, o, k);
                if (!proved)
                {
                    if (!(bool)containsM.Invoke(visited, new object[] { o })) throw new InvalidOperationException("token map not filled: Add on " + addM.DeclaringType.FullName + " left the visited table without the first object");
                    proved = true;
                }
                if (o is Sim) sims++; else objects++;
            }
            foreach (Household h in Household.sHouseholdList)
            {
                if (h == null) continue;
                PageToken k = new PageToken(); k.Kind = PageToken.kHousehold; k.Id = h.HouseholdId;
                Put(writer, add, h, k); hhs++;
                foreach (SimDescription d in h.AllSimDescriptions)
                {
                    if (d == null) continue;
                    PageToken dk = new PageToken(); dk.Kind = PageToken.kDescription; dk.Id = d.SimDescriptionId;
                    Put(writer, add, d, dk); descs++;
                }
            }
            foreach (KeyValuePair<object, PageToken> e in sStatics) { Put(writer, add, e.Key, e.Value); statics++; }
            if (!proved) throw new InvalidOperationException("token map not proved: no outside object to check");
            return "object " + objects + " sim " + sims + " description " + descs + " household " + hhs + " static " + statics;
        }

        static void Put(ScriptCore.PersistWriter writer, VisitedAdd add, object outside, PageToken token)
        {
            add(outside, writer.AddObject(token));
        }

        // ---- drop ----

        static string Drop()
        {
            if (sStage != kWritten) return "REFUSED no written page (stage " + sStage + ")";
            Lot lot = Find(sLot);
            // checked again, lot and every object: ticks may have passed since 'out'
            string why = Refusal(lot, BuildScope());
            if (why != null) return "REFUSED lot 0x" + sLot.ToString("X16") + ": " + why + " (page stays on disk, lot untouched)";
            int page = Native.PageOk(sLot); // header, length, CRC and index of the page on disk, and that it is this lot's
            // [PagedLots] Oop=1: 3 = the store's verify of the new page is still running; wait for it, bounded (docs/025 §4.3)
            int tries = 0;
            for (; page == 3 && tries < 60; tries++)
            {
                try { Simulator.Sleep(10); } catch (Exception) { break; } // not in a task (a console call): no wait
                page = Native.PageOk(sLot);
            }
            if (tries > 0) Say("p1: drop waited " + tries + " tries for the store's verify, page check " + page);
            if (page != 0) return "REFUSED the page on disk is not good for this lot (" + page + ", lot untouched)";
            if (Native.Last(2) != (uint)sBefore.Count || Native.Last(3) != Hash(sBefore)) return "REFUSED page header does not match the census (lot untouched)";
            List<ulong> ids = new List<ulong>();
            List<string> now = Census(sLot, ids);
            if (now.Count != sBefore.Count || Hash(now) != Hash(sBefore)) return "REFUSED lot changed since page-out (lot untouched)";
            why = ObjectsRefusal(lot, ids); // the exact id list about to be destroyed
            if (why != null) return "REFUSED " + why + " (lot untouched)";
            sStage = kDropped;
            int destroyed = 0, gone = 0;
            foreach (ulong id in ids)
            {
                IScriptProxy p = Simulator.GetProxy(new ObjectGuid(id));
                GameObject o = p == null ? null : p.Target as GameObject;
                if (o == null) { gone++; continue; } // went with its parent
                try { o.Destroy(); destroyed++; } catch (Exception e) { Say("p1 drop: " + id.ToString("X16") + " Destroy threw " + e.GetType().Name); }
            }
            int left = Native.LotCount(sLot);
            Say("p1 drop: destroyed " + destroyed + ", gone with a parent " + gone + ", left in the native lot vector " + left);
            Native.Imposter(sLot, 1); // the destroys must not leave the lot marked for an imposter rebuild while it is empty
            Native.Mem("after drop");
            for (int i = 0; i < left && i < 20; i++) Say("p1 drop: left " + Native.LotObject(sLot, i).ToString("X16"));
            return left == 0 ? "PASS drop " + ids.Count : "FAIL drop left " + left + " objects (page-in will report the id clashes)";
        }

        // ---- page-in ----

        // one script tick, in ms: the task yields and comes back on the next tick
        internal static double Tick()
        {
            if (!AtlasNative.Has(AtlasNative.kP1)) return 0; // never call a missing internal call (icall-guard-check)
            ulong t = Native.Micros();
            Simulator.Sleep(0);
            return (Native.Micros() - t) / 1000.0;
        }

        static string In()
        {
            if (!AtlasNative.Has(AtlasNative.kP1)) return "REFUSED " + AtlasNative.Missing(AtlasNative.kP1); // never call a missing internal call (icall-guard-check)
            if (sStage != kDropped) return "REFUSED nothing dropped (stage " + sStage + ")";
            double tickBase = 0;
            for (int i = 0; i < 20; i++) tickBase += Tick();
            tickBase /= 20;
            if (sStage != kDropped) return "REFUSED the world changed while the base ticks were timed (stage " + sStage + ")";
            // id clash guard (docs/016 §7): an id of the page handed out again while it was out
            int clash = 0;
            foreach (string line in sBefore)
                if (Simulator.GetProxy(new ObjectGuid(ulong.Parse(line.Substring(0, 16), System.Globalization.NumberStyles.HexNumber))) != null) clash++;
            if (clash != 0) return "REFUSED " + clash + " page ids are live (left by drop or reissued); the lot stays dropped";
            PageMarshaler.sRead = PageMarshaler.sUnresolved = 0; PageMarshaler.sFirstUnresolved = null;
            int gc0 = GC.CollectionCount(0);
            sCritical = true;
            int rc = Native.In(LoadSaveManager.GetCurrentGameGuid(), GameUtils.GetCurrentWorld().ToString());
            sCritical = false;
            // docs/023 step 8: the new objects' OnLoad / OnStartup run on the next script tick
            int gc1 = GC.CollectionCount(0);
            double tick1 = Tick(), tick2 = -1, tick3 = -1;
            if (tick1 <= tickBase) { tick2 = Tick(); tick3 = Tick(); } // the init ran at another point of the tick than assumed
            Say("p1 time init: tick after page-in " + tick1.ToString("F2") + " ms, base " + tickBase.ToString("F2") + " ms (20 ticks), gc " + gc0 + " / " + gc1 + " / " + GC.CollectionCount(0)
                + (tick2 < 0 ? "" : "; not above base, next two ticks " + tick2.ToString("F2") + " and " + tick3.ToString("F2") + " ms"));
            Say("p1 in: native " + rc + ", tokens read " + PageMarshaler.sRead + ", unresolved " + PageMarshaler.sUnresolved + (PageMarshaler.sFirstUnresolved == null ? "" : " first " + PageMarshaler.sFirstUnresolved));
            if (rc == -20 || rc == -21 || rc == -99) { Damage("page-in " + rc + ": the lot may be partly created"); return "FAIL page-in " + rc; }
            if (rc != 0) return "REFUSED page-in " + rc + " (nothing loaded, the lot stays dropped; 'in' can be retried)";
            sStage = kIn;
            Native.Imposter(sLot, 2);
            Rings.RegenAfterPageIn(sLot);
            Native.Mem("after in");
            if (PageMarshaler.sUnresolved != 0) { Damage("unresolved tokens: paged-in objects hold null where they held an object"); return "FAIL in unresolved tokens " + PageMarshaler.sUnresolved; }
            return "PASS in";
        }

        // ---- loader A (Atlas docs/023 §9, build A) ----

        // Household rule of loader A: the probe never pages a household lot, so one never gets here; checked again,
        // and an unknown active household refuses.
        internal static string HouseholdRefusal(Lot lot)
        {
            if (lot == null) return "lot not found";
            Sim active = Sim.ActiveActor; Household hh = Household.ActiveHousehold;
            if (active == null || hh == null) return "active household unknown";
            if (lot == LotManager.ActiveLot || lot == LotManager.ActiveLotPending) return "active lot";
            if (lot.Household != null || hh.LotHome == lot) return "a household lives here";
            foreach (Sims3.UI.IPropertyData p in hh.RealEstateManager.AllProperties) if (p.LotId == lot.LotId) return "household property";
            return null;
        }

        static int sPace;
        static bool sSaveHook;

        // Pre-save gate. EA's Gameflow.DisableSave cannot be used: it keys on a running interaction of a Sim. Two nets
        // instead, both releasing every parked proxy (state 4 -> EA's own 0) before the save can meet one:
        // 1. every loader A tick: OptionsModel.SaveGameInProgress (menu, autosave, NRaas Saver, the harness). EA's save
        //    task sets it and then yields one tick (Simulator.Sleep(0)) before it checks and writes, so in the usual
        //    order the release and the inits run before the write;
        // 2. inside the save, synchronously: LoadSaveManager.ObjectGroupSaving, the first script object group the save
        //    writes (covers saves outside OptionsModel). Whether EA walks the pending list before that is not read.
        // loadA also refuses to start while a save is in progress.
        public static void HookSave()
        {
            if (sSaveHook) return;
            try { LoadSaveManager.ObjectGroupSaving += OnGroupSaving; sSaveHook = true; }
            catch (Exception e) { Say("atlas:loadA save-hook-failed lot=0x0000000000000000 LoadSaveManager.ObjectGroupSaving not hooked: " + e.GetType().Name); }
            int on;
            if (!AtlasNative.Has(AtlasNative.kP1)) on = -1;
            else try { on = Native.LoadASaveDrain(-1); } catch (Exception) { on = -1; }
            if (on != 0) return; // LoaderA=0 or shape check failed: no save bracket handler for loader A
            string why = SaveBracket.Register("loadA", 10, delegate(string kind, bool travelling) { SaveDrain(kind); return null; },
                delegate(object token, string kind, uint result) { SaveDrainEnd(); });
            if (why != null) Say("atlas:loadA save-hook-failed lot=0x0000000000000000 save bracket: " + why);
            else Say("atlas:loadA save-hook lot=0x0000000000000000 drain registered in SaveBracket (order 10) on LoadSaveManager.SaveGame and SaveTravel");
        }

        // Inside the save prefix, in the save task (docs/023 §9.10.1): no new park or call (latched), every parked node
        // released, then one yield per pass until EA's own pass has initialised every released node (none left at state
        // 0 or 1), at most 10 passes. The save goes on either way; ObjectGroupSaving stays as the last net.
        internal static void SaveDrain(string what)
        {
            int left;
            if (!AtlasNative.Has(AtlasNative.kP1)) return;
            try { left = Native.LoadASaveDrain(1); } catch (Exception) { return; }
            if (left == -2) return; // loader A not in flight
            int passes = 0;
            try
            {
                while (left > 0 && passes < 10) { Simulator.Sleep(0); passes++; left = Native.LoadASaveDrain(2); }
            }
            catch (Exception e) { Say("atlas:loadA save-drain-failed lot=0x" + sLot.ToString("X16") + " yield threw " + e.GetType().Name + " (" + what + ")"); }
            Say("atlas:loadA save-drain lot=0x" + sLot.ToString("X16") + " passes=" + passes + " left=" + left + " (" + what + ")");
            if (left != 0)
            {
                Say("atlas:loadA save-drain-timeout lot=0x" + sLot.ToString("X16") + " " + left + " released nodes not initialised after " + passes + " passes; " + (what == "save" ? "the save guard refuses a normal save" : "a travel save cannot be refused, it goes on"));
                try { Native.LoadASaveDrain(3); } catch (Exception) { } // AtlasSaveBlock: the save guard refuses a normal save at 0x742A50
            }
        }

        internal static void SaveDrainEnd()
        {
            if (AtlasNative.Has(AtlasNative.kP1)) { try { Native.LoadASaveDrain(0); } catch (Exception) { } }
        }

        static void OnGroupSaving(IScriptObjectGroup group)
        {
            if (AtlasNative.Has(AtlasNative.kP1)) { try { Native.LoadAHurry("a save is writing"); } catch (Exception) { } }
        }

        // For the harness: caps loader A's release batch for the next loadA and releases only every everyTicks ticks
        // (1, 10 hold a dense lot open for many seconds: the window of the save-while-in-flight step); 0, 0 = no cap.
        public static string Pace(int maxPerTick, int everyTicks)
        {
            if (maxPerTick < 0 || maxPerTick > 255) maxPerTick = 0;
            if (everyTicks < 0 || everyTicks > 255) everyTicks = 0;
            sPace = maxPerTick | everyTicks << 8;
            return "pace " + maxPerTick + " every " + everyTicks;
        }

        // Checked before every loader A step: a reason to release every parked proxy now, or null. Household,
        // selected and unknown-scope Sims (no description or no household) within FarM of the lot or referring to it,
        // and the lot becoming the active or pending active lot.
        internal static string HurryReason(Lot lot, float far)
        {
            if (lot == null) return "lot not found";
            if (lot == LotManager.ActiveLot || lot == LotManager.ActiveLotPending) return "active or pending active lot";
            Household hh = Household.ActiveHousehold;
            Sim selected = Sim.ActiveActor;
            if (hh == null || selected == null) return "active household unknown";
            foreach (Sim sim in Sims3.Gameplay.Queries.GetObjects<Sim>())
            {
                if (sim == null || sim.HasBeenDestroyed) continue;
                bool watched = sim == selected || sim.SimDescription == null || sim.Household == null || sim.Household == hh;
                if (!watched) continue;
                if (Dist(sim.Position, lot) < far || HouseboatGuard.Near(sim, lot, far)) return "household or unknown Sim 0x" + sim.ObjectId.Value.ToString("X16") + " within " + far + " m";
                string why = SimRefers(sim, lot);
                if (why != null) return "household or unknown Sim 0x" + sim.ObjectId.Value.ToString("X16") + ": " + why;
            }
            return null;
        }

        // Page-in of the dropped lot through the dispatch: loader A when atlas.ini has LoaderA=1, else EA's path (the
        // same as "in"). Only the paged lot is accepted; a main-world lot keeps EA's load and has no page to load.
        static string LoadA(ulong lotId)
        {
            if (sStage != kDropped) return "REFUSED nothing dropped (stage " + sStage + ")";
            if (lotId != 0 && lotId != sLot) return "REFUSED lot 0x" + lotId.ToString("X16") + " is not a paged lot (EA's load path owns it)";
            string why;
            try { why = HouseholdRefusal(Find(sLot)); } catch (Exception e) { why = "check threw " + e.GetType().Name + " (unknown scope)"; }
            if (why != null) return "REFUSED household rule: " + why + " (the lot stays dropped)";
            if (Sims3.Gameplay.UI.Responder.Instance.OptionsModel.SaveGameInProgress) return "REFUSED a save is in progress (the lot stays dropped)";
            double tickBase = 0;
            for (int i = 0; i < 20; i++) tickBase += Tick();
            tickBase /= 20;
            if (sStage != kDropped) return "REFUSED the world changed while the base ticks were timed (stage " + sStage + ")";
            int clash = 0;
            foreach (string line in sBefore)
                if (Simulator.GetProxy(new ObjectGuid(ulong.Parse(line.Substring(0, 16), System.Globalization.NumberStyles.HexNumber))) != null) clash++;
            if (clash != 0) return "REFUSED " + clash + " page ids are live (left by drop or reissued); the lot stays dropped";
            PageMarshaler.sRead = PageMarshaler.sUnresolved = 0; PageMarshaler.sFirstUnresolved = null;
            int gc0 = GC.CollectionCount(0), steps = 0;
            ulong t0 = Native.Micros();
            sCritical = true;
            int rc = Native.LoadABegin(LoadSaveManager.GetCurrentGameGuid(), GameUtils.GetCurrentWorld().ToString(), (int)(tickBase * 1000), sPace);
            int saveTries = 0, hurried = 0;
            string firstHurry = null;
            bool saving = false;
            Lot lot = Find(sLot);
            float far = Native.FarM();
            try
            {
                while (rc == 1)
                {
                    Simulator.Sleep(0);
                    bool now = false;
                    try { now = Sims3.Gameplay.UI.Responder.Instance.OptionsModel.SaveGameInProgress; } catch (Exception) { now = true; }
                    if (now && !saving) saveTries++;
                    saving = now;
                    string hurry;
                    if (now) hurry = "a save is starting";
                    else try { hurry = HurryReason(lot, far); } catch (Exception e) { hurry = "check threw " + e.GetType().Name + " (unknown scope)"; }
                    if (hurry != null && Native.LoadAHurry(hurry) == 1) { hurried++; if (firstHurry == null) firstHurry = hurry; }
                    if (OwnReader.Tick(sLot, now, now ? null : hurry)) { steps++; continue; } // our reader's slice this tick (OwnReader=0: never)
                    rc = Native.LoadAStep(); steps++;
                }
            }
            finally { if (rc == 1) Native.LoadAAbort(); try { OwnReader.End(sLot, rc); } catch (Exception) { } } // a script exception out of a step: release what is parked
            Say("atlas:loadA script-summary lot=0x" + sLot.ToString("X16") + " " + saveTries + " saves started during the page-in, hurry " + hurried + (firstHurry != null ? " (first: " + firstHurry + ")" : ""));
            sCritical = false;
            int path = Native.LoadAPath();
            Say("atlas:loadA script-result lot=0x" + sLot.ToString("X16") + " native " + rc + ", path " + (path == 2 ? "A" : path == 1 ? "EA" : "none") + ", " + steps + " ticks, " + ((Native.Micros() - t0) / 1000.0).ToString("F2") + " ms wall, base tick " + tickBase.ToString("F2")
                + " ms, gc " + gc0 + " / " + GC.CollectionCount(0) + ", tokens read " + PageMarshaler.sRead + ", unresolved " + PageMarshaler.sUnresolved + (PageMarshaler.sFirstUnresolved == null ? "" : " first " + PageMarshaler.sFirstUnresolved));
            if (rc == -20 || rc == -21 || rc == -31 || rc == -99) { Damage("loadA " + rc + ": the lot may be partly created or not initialised"); return "FAIL loadA " + rc; }
            if (rc != 0) return "REFUSED loadA " + rc + " (nothing loaded, the lot stays dropped; 'loadA' can be retried)";
            sStage = kIn;
            Native.Imposter(sLot, path == 2 ? 3 : 2); // loader A published EA's value of the byte itself
            Native.Mem("after in");
            if (PageMarshaler.sUnresolved != 0) { Damage("unresolved tokens: paged-in objects hold null where they held an object"); return "FAIL loadA unresolved tokens " + PageMarshaler.sUnresolved; }
            return "PASS loadA path " + (path == 2 ? "A" : "EA");
        }

        // ---- verify ----

        static string Verify()
        {
            if (sStage != kIn && sStage != kInReloaded) return "REFUSED no paged-in lot in this session (stage " + sStage + ")";
            ulong lotId = ((ulong)Native.Last(1) << 32) | Native.Last(0);
            if (lotId == 0 || lotId != sLot) return "REFUSED no page header on disk for lot 0x" + sLot.ToString("X16");
            Lot lot = Find(lotId);
            if (lot == null) return "FAIL lot 0x" + lotId.ToString("X16") + " not in this world";
            List<string> now = Census(lotId, null);
            uint want = Native.Last(3), have = Hash(now);
            int diffs = 0;
            if (sBefore != null)
            {
                Dictionary<string, bool> b = new Dictionary<string, bool>();
                foreach (string s in sBefore) b[s] = true;
                foreach (string s in now) { if (!b.Remove(s) && diffs++ < 20) Say("p1 verify: extra " + s); }
                foreach (string s in b.Keys) if (diffs++ < 20) Say("p1 verify: missing " + s);
            }
            bool complete;
            int dangling = Dangling(lot, out complete);
            Say("p1 verify: lot 0x" + lotId.ToString("X16") + " objects " + now.Count + " (page " + Native.Last(2) + "), census 0x" + have.ToString("X8") + " (page 0x" + want.ToString("X8") + "), dangling " + dangling + (complete ? "" : " (walk stopped at its node cap)"));
            if (now.Count != (int)Native.Last(2) || have != want) return "FAIL verify census differs (" + diffs + " lines)";
            if (dangling != 0) return "FAIL verify dangling " + dangling;
            return complete ? "PASS verify objects " + now.Count : "FAIL verify dangling walk incomplete";
        }

        // Walks instance fields from the lot's objects (depth 6, 100,000 nodes) and counts game objects that are
        // destroyed or have no proxy: a reference the page brought back to something that no longer exists.
        static int Dangling(Lot lot, out bool complete)
        {
            Dictionary<object, bool> seen = new Dictionary<object, bool>(new ByReference());
            Queue<KeyValuePair<object, int>> q = new Queue<KeyValuePair<object, int>>();
            foreach (GameObject o in lot.GetObjects<GameObject>()) { seen[o] = true; q.Enqueue(new KeyValuePair<object, int>(o, 0)); }
            List<object> kids = new List<object>();
            int bad = 0, nodes = 0;
            complete = true;
            while (q.Count > 0)
            {
                if (++nodes > 100000) { complete = false; break; }
                KeyValuePair<object, int> e = q.Dequeue();
                object o = e.Key;
                GameObject g = o as GameObject;
                if (g != null)
                {
                    if (g.HasBeenDestroyed || g.Proxy == null) { if (bad++ < 20) Say("p1 verify: dangling " + g.GetType().FullName); continue; }
                    if (e.Value > 0 && (g.LotCurrent != lot || g is Sim)) continue; // outside the page: checked, not walked
                }
                if (e.Value >= 6 || o is Lot || o is SimDescription || o is Household) continue;
                Children(o, kids);
                foreach (object v in kids)
                {
                    if (v.GetType().IsValueType) { q.Enqueue(new KeyValuePair<object, int>(v, e.Value + 1)); continue; }
                    if (seen.ContainsKey(v)) continue;
                    seen[v] = true;
                    q.Enqueue(new KeyValuePair<object, int>(v, e.Value + 1));
                }
            }
            return bad;
        }

        // ---- clean ----

        static string Clean()
        {
            if (!AtlasNative.Has(AtlasNative.kP1)) return "REFUSED " + AtlasNative.Missing(AtlasNative.kP1); // never call a missing internal call (icall-guard-check)
            if (sStage == kWritten || sStage == kDropped) return "REFUSED a page is out (stage " + sStage + "): its file may be the only copy of the lot's objects";
            int n = Native.Clean();
            if (n < 0) return "REFUSED native clean " + n;
            sStage = kNone; sLot = 0; sBefore = null;
            return "PASS clean " + n + " files";
        }
    }
}
