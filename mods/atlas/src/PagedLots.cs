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
// active household is unknown, when any Sim is on it, lives on it, or holds an interaction, posture or exit slot on
// it. [Experimental] HouseholdToo never applies: this is a destroy and a recreate.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Text;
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
    public static class Native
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
        // page-in of the last written page: 0 = ok
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int In();
        // last page header on disk (survives a reload and a restart): 0 lot id low, 1 lot id high, 2 count, 3 census hash; 0 when none
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern uint Last(int what);
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int FarM();
    }

    public class Instantiator
    {
        [Tunable] protected static bool kInstantiator = false;

        static Instantiator()
        {
            World.OnWorldLoadFinishedEventHandler += delegate { PollTask.Start(); };
            World.OnWorldQuitEventHandler += delegate { PollTask.Halt(); };
        }
    }

    // Serves the file-drop command once a second on the sim thread, inside a script task (the context EA's own save
    // and load script calls run in). Not started when the native half is absent or off.
    public class PollTask : Task
    {
        static PollTask sInstance;
        bool mRunning = true;

        public static void Start()
        {
            Halt();
            try { if (Native.Version() <= 0) return; } catch (Exception) { return; }
            sInstance = new PollTask();
            Simulator.AddObject(sInstance);
            PagedLots.Say("p1: script half ready, native probe version " + Native.Version());
        }

        public static void Halt()
        {
            if (sInstance != null) { sInstance.mRunning = false; sInstance = null; }
        }

        public override void Simulate()
        {
            while (mRunning)
            {
                try
                {
                    int cmd = Native.Poll();
                    if (cmd != 0) PagedLots.Run(cmd, Native.PollArg());
                }
                catch (Exception e) { PagedLots.Say("p1: RESULT FAIL command threw " + e.GetType().Name + ": " + e.Message); }
                Simulator.Sleep(30);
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
        public const int kCmdInspect = 1, kCmdOut = 2, kCmdDrop = 3, kCmdIn = 4, kCmdVerify = 5, kCmdRun = 6, kCmdStatus = 7;
        static readonly string[] kGameplay = { "Sims3GameplaySystems", "Sims3GameplayObjects", "Sims3StoreObjects" };

        // state of the one probe lot of this session (statics survive an in-process reload)
        static ulong sLot;              // lot of the last page-out
        static int sStage;              // 0 none, 1 page written, 2 dropped, 3 paged in
        static List<string> sBefore;    // sorted "id:class" lines before page-out
        static Dictionary<object, PageToken> sStatics; // live static object -> token, built once

        public static void Say(string line)
        {
            try { Native.Log(line); } catch (Exception) { }
        }

        // Entry for the harness (ts3agent reflect_call "Atlas.PagedLots.Command", one string) and for people.
        // "inspect", "out <lot|auto>", "drop", "in", "verify", "run <lot|auto>", "status"; lot id decimal or 0x hex.
        public static string Command(string text)
        {
            string[] w = (text ?? "").Trim().Split(' ');
            int cmd = Array.IndexOf(new string[] { "", "inspect", "out", "drop", "in", "verify", "run", "status" }, w[0]);
            ulong arg = 0;
            if (w.Length > 1 && w[1] != "auto")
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
                if (Native.Version() <= 0) return "p1: RESULT REFUSED native probe off";
                switch (cmd)
                {
                    case kCmdInspect: r = Inspect(); break;
                    case kCmdOut: r = Out(arg); break;
                    case kCmdDrop: r = Drop(); break;
                    case kCmdIn: r = In(); break;
                    case kCmdVerify: r = Verify(); break;
                    case kCmdStatus: r = "PASS status stage " + sStage + " lot 0x" + sLot.ToString("X16"); break;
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
            catch (Exception e) { r = "FAIL " + e.GetType().Name + ": " + e.Message + " at " + FirstFrame(e); }
            r = "p1: RESULT " + r;
            Say(r);
            return r;
        }

        static string FirstFrame(Exception e)
        {
            string s = e.StackTrace ?? "";
            int n = s.IndexOf('\n');
            return (n > 0 ? s.Substring(0, n) : s).Trim();
        }

        // ---- which lot ----

        // null = the lot may be paged; else the reason it is refused. Any doubt or exception refuses.
        static string Refusal(Lot lot)
        {
            try
            {
                if (lot == null) return "no such lot";
                if (lot.IsWorldLot) return "world lot";
                Sim active = Sim.ActiveActor;
                Household hh = Household.ActiveHousehold;
                if (active == null || hh == null) return "active household unknown";
                if (lot == LotManager.ActiveLot || lot == LotManager.ActiveLotPending) return "active lot";
                if (lot.Household == hh || hh.LotHome == lot) return "household home lot";
                if (lot.Household != null) return "a household lives here (probe pages unoccupied and community lots only)";
                foreach (Sims3.UI.IPropertyData p in hh.RealEstateManager.AllProperties) if (p.LotId == lot.LotId) return "household property";
                if (lot.IsHouseboatLot()) return "pinned: houseboat";
                if (lot.GetSimsCount() != 0) return "a Sim is on the lot";
                float far = Native.FarM();
                foreach (Sim s in hh.AllActors) if (s != null && Dist(s.Position, lot) < far) return "nearer than " + far + " m to a household Sim";
                if (Dist(CameraController.GetTarget(), lot) < far) return "nearer than " + far + " m to the camera";
                foreach (Sim s in Sims3.Gameplay.Queries.GetObjects<Sim>())
                {
                    string why = SimRefers(s, lot);
                    if (why != null) return "Sim reference: " + why;
                }
                foreach (GameObject o in lot.GetObjects<GameObject>())
                {
                    if (o is Sim) return "a Sim is on the lot";
                    if (o is RabbitHole) return "pinned: rabbit hole";
                    if (o is IUrnstone) return "pinned: urnstone";
                    if (Array.IndexOf(kGameplay, o.GetType().Assembly.GetName().Name) < 0) return "object of unknown scope (" + o.GetType().FullName + ")";
                }
                int n = Native.LotCount(lot.LotId);
                if (n < 0) return "native lot not found";
                if (n == 0) return "no objects";
                return null;
            }
            catch (MissingMethodException) { throw; }
            catch (Exception e) { return "check threw " + e.GetType().Name + " (unknown scope)"; }
        }

        static float Dist(Vector3 p, Lot lot)
        {
            Vector3 c = lot.Position;
            float dx = p.x - c.x, dz = p.z - c.z;
            return (float)Math.Sqrt(dx * dx + dz * dz);
        }

        static bool On(object o, Lot lot)
        {
            GameObject g = o as GameObject;
            return g != null && !g.HasBeenDestroyed && g.LotCurrent == lot;
        }

        // docs/016 §5, stricter where that was cheaper: any routing Sim blocks, whatever its destination.
        static string SimRefers(Sim s, Lot lot)
        {
            if (s == null || s.HasBeenDestroyed) return null;
            if (s.LotCurrent == lot) return "on the lot";
            if (s.LotHome == lot) return "home lot";
            SimRoutingComponent rc = s.SimRoutingComponent;
            if (rc == null) return "no routing component (unknown scope)";
            if (rc.IsRouting) return "a Sim is routing";
            FieldInfo f = typeof(SimRoutingComponent).GetField("RouteCurrentObject", BindingFlags.Instance | BindingFlags.NonPublic);
            IScriptProxy ex = f == null ? null : f.GetValue(rc) as IScriptProxy;
            if (ex != null && On(ex.Target, lot)) return "exit slot";
            if (s.Posture != null && On(s.Posture.Container, lot)) return "posture container";
            if (s.InteractionQueue != null)
                foreach (InteractionInstance i in s.InteractionQueue.InteractionList)
                    if (i != null && On(i.Target, lot)) return "queued interaction";
            return null;
        }

        static Lot Find(ulong id)
        {
            foreach (Lot l in LotManager.AllLots) if (l.LotId == id) return l;
            return null;
        }

        static string Inspect()
        {
            int native = Native.Inspect();
            int ok = 0, all = 0;
            Lot best = null; float bestD = -1;
            Vector3 cam = CameraController.GetTarget();
            foreach (Lot l in LotManager.AllLots)
            {
                all++;
                string why = Refusal(l);
                float d = Dist(cam, l);
                Say("p1 lot 0x" + l.LotId.ToString("X16") + " '" + l.Name + "' objects " + Native.LotCount(l.LotId) + " dist " + (int)d + " m: " + (why ?? "pageable"));
                if (why == null) { ok++; if (d > bestD) { bestD = d; best = l; } }
            }
            return (native == 0 ? "PASS" : "FAIL native inspect " + native + ",") + " inspect lots " + all + " pageable " + ok + " auto 0x" + (best == null ? 0UL : best.LotId).ToString("X16");
        }

        static Lot Auto()
        {
            Lot best = null; float bestD = -1;
            Vector3 cam = CameraController.GetTarget();
            foreach (Lot l in LotManager.AllLots)
            {
                float d = Dist(cam, l);
                if (d > bestD && Refusal(l) == null) { bestD = d; best = l; }
            }
            return best;
        }

        // ---- census ----

        static List<string> Census(ulong lotId, List<ulong> ids)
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

        static uint Hash(List<string> lines)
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
            if (sStage == 1 || sStage == 2) return "REFUSED a page of lot 0x" + sLot.ToString("X16") + " is out (stage " + sStage + "), run 'in' first";
            Lot lot = lotId == 0 ? Auto() : Find(lotId);
            if (lotId == 0 && lot == null) return "REFUSED no pageable lot in this world";
            string why = Refusal(lot);
            if (why != null) return "REFUSED lot 0x" + lotId.ToString("X16") + ": " + why;
            List<string> before = Census(lot.LotId, null);
            string saveId = null;
            try { using (LoadSaveFileInfo info = LoadSaveManager.GetCurrentSaveGameInfo()) saveId = info != null ? info.ID : null; } catch (Exception) { }
            long t0 = Simulator.TicksElapsed();
            int rc = Native.OutBegin(lot.LotId, saveId ?? "", GameUtils.GetCurrentWorld().ToString(), LoadSaveManager.GetCurrentGameGuid(), t0);
            if (rc != 0) return "FAIL page-out begin " + rc + " (lot untouched)";
            string seeded;
            try { seeded = Seed(lot); }
            catch (Exception e) { seeded = "seed threw " + e.GetType().Name + ": " + e.Message; }
            // the cycle is open: it must be ended whatever the seeding did, so the write always runs
            rc = Native.OutWrite(before.Count, Hash(before));
            Say("p1 out: lot 0x" + lot.LotId.ToString("X16") + " '" + lot.Name + "' objects " + before.Count + " census 0x" + Hash(before).ToString("X8") + ", tokens " + seeded);
            if (rc != 0) return "FAIL page-out write " + rc + " (lot untouched)";
            if (seeded.StartsWith("seed threw")) return "FAIL " + seeded + " (page written without tokens, lot untouched)";
            sLot = lot.LotId; sBefore = before; sStage = 1;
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

        class ByReference : IEqualityComparer<object>
        {
            bool IEqualityComparer<object>.Equals(object a, object b) { return ReferenceEquals(a, b); }
            int IEqualityComparer<object>.GetHashCode(object o) { return RuntimeHelpers.GetHashCode(o); }
        }

        // Seeds EA's current writer: each outside object is mapped to the stream index of its token, so the writer
        // emits the token wherever the object is referenced (the writer looks its visited table up first).
        // shortcut: every outside object gets a token record whether the lot refers to it or not (tens of thousands of
        // small records in the page); P2 makes this lazy or prunes unreferenced tokens.
        static string Seed(Lot lot)
        {
            Type lsm = FindType("ScriptCore.LoadSaveManager");
            FieldInfo wf = lsm == null ? null : lsm.GetField("mObjectGroupWriter", BindingFlags.Static | BindingFlags.NonPublic);
            object writer = wf == null ? null : wf.GetValue(null);
            if (writer == null) throw new InvalidOperationException("no current writer");
            FieldInfo vf = writer.GetType().GetField("mVisited", BindingFlags.Instance | BindingFlags.NonPublic);
            object visited = vf == null ? null : vf.GetValue(writer);
            MethodInfo add = visited == null ? null : visited.GetType().GetMethod("Add", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
            MethodInfo addObject = writer.GetType().GetMethod("AddObject", BindingFlags.Instance | BindingFlags.Public);
            if (add == null || addObject == null) throw new InvalidOperationException("writer shape changed");
            if (sStatics == null) BuildStatics();
            int objects = 0, sims = 0, descs = 0, hhs = 0, statics = 0;
            foreach (GameObject o in Sims3.Gameplay.Queries.GetObjects<GameObject>())
            {
                if (o == null || o.HasBeenDestroyed || o.LotCurrent == lot && !(o is Sim)) continue; // the lot's own objects are the page
                PageToken k = new PageToken(); k.Kind = PageToken.kObject; k.Id = o.ObjectId.Value;
                Put(writer, visited, add, addObject, o, k);
                if (o is Sim) sims++; else objects++;
            }
            foreach (Household h in Household.sHouseholdList)
            {
                if (h == null) continue;
                PageToken k = new PageToken(); k.Kind = PageToken.kHousehold; k.Id = h.HouseholdId;
                Put(writer, visited, add, addObject, h, k); hhs++;
                foreach (SimDescription d in h.AllSimDescriptions)
                {
                    if (d == null) continue;
                    PageToken dk = new PageToken(); dk.Kind = PageToken.kDescription; dk.Id = d.SimDescriptionId;
                    Put(writer, visited, add, addObject, d, dk); descs++;
                }
            }
            foreach (KeyValuePair<object, PageToken> e in sStatics) { Put(writer, visited, add, addObject, e.Key, e.Value); statics++; }
            return "object " + objects + " sim " + sims + " description " + descs + " household " + hhs + " static " + statics;
        }

        static void Put(object writer, object visited, MethodInfo add, MethodInfo addObject, object outside, PageToken token)
        {
            int index = (int)addObject.Invoke(writer, new object[] { token });
            add.Invoke(visited, new object[] { outside, index });
        }

        // ---- drop ----

        static string Drop()
        {
            if (sStage != 1) return "REFUSED no written page (stage " + sStage + ")";
            Lot lot = Find(sLot);
            string why = Refusal(lot); // checked again: ticks may have passed since 'out'
            if (why != null) return "REFUSED lot 0x" + sLot.ToString("X16") + ": " + why + " (page stays on disk, lot untouched)";
            if (Native.Last(2) != (uint)sBefore.Count || Native.Last(3) != Hash(sBefore)) return "REFUSED page header does not match the census (lot untouched)";
            List<ulong> ids = new List<ulong>();
            List<string> now = Census(sLot, ids);
            if (Hash(now) != Hash(sBefore)) return "REFUSED lot changed since page-out (lot untouched)";
            int destroyed = 0, gone = 0, noScript = 0;
            foreach (ulong id in ids)
            {
                IScriptProxy p = Simulator.GetProxy(new ObjectGuid(id));
                IScriptObject o = p == null ? null : p.Target as IScriptObject;
                if (p == null) { gone++; continue; } // went with its parent
                if (o == null) { noScript++; continue; }
                try { o.Destroy(); destroyed++; } catch (Exception e) { Say("p1 drop: " + id.ToString("X16") + " Destroy threw " + e.GetType().Name); }
            }
            sStage = 2;
            int left = Native.LotCount(sLot);
            Say("p1 drop: destroyed " + destroyed + ", gone with a parent " + gone + ", no script object " + noScript + ", left in the native lot vector " + left);
            for (int i = 0; i < left && i < 20; i++) Say("p1 drop: left " + Native.LotObject(sLot, i).ToString("X16"));
            return left == 0 ? "PASS drop " + ids.Count : "FAIL drop left " + left + " objects (page-in will report the id clashes)";
        }

        // ---- page-in ----

        static string In()
        {
            if (sStage != 2) return "REFUSED nothing dropped (stage " + sStage + ")";
            // id clash guard (docs/016 §7): an id of the page handed out again while it was out
            int clash = 0;
            foreach (string line in sBefore)
                if (Simulator.GetProxy(new ObjectGuid(ulong.Parse(line.Substring(0, 16), System.Globalization.NumberStyles.HexNumber))) != null) clash++;
            if (clash != 0) Say("p1 in: " + clash + " page ids are live before page-in (left by drop or reissued)");
            PageMarshaler.sRead = PageMarshaler.sUnresolved = 0; PageMarshaler.sFirstUnresolved = null;
            int rc = Native.In();
            sStage = 3;
            Say("p1 in: native " + rc + ", tokens read " + PageMarshaler.sRead + ", unresolved " + PageMarshaler.sUnresolved + (PageMarshaler.sFirstUnresolved == null ? "" : " first " + PageMarshaler.sFirstUnresolved));
            if (rc != 0) return "FAIL page-in " + rc;
            return PageMarshaler.sUnresolved == 0 ? "PASS in" : "FAIL in unresolved tokens " + PageMarshaler.sUnresolved;
        }

        // ---- verify ----

        static string Verify()
        {
            ulong lotId = ((ulong)Native.Last(1) << 32) | Native.Last(0);
            if (lotId == 0) return "REFUSED no page header on disk";
            if (sStage == 1 || sStage == 2) return "REFUSED page is out (stage " + sStage + ")";
            Lot lot = Find(lotId);
            if (lot == null) return "FAIL lot 0x" + lotId.ToString("X16") + " not in this world";
            List<string> now = Census(lotId, null);
            uint want = Native.Last(3), have = Hash(now);
            int diffs = 0;
            if (sBefore != null && sLot == lotId)
            {
                Dictionary<string, bool> b = new Dictionary<string, bool>();
                foreach (string s in sBefore) b[s] = true;
                foreach (string s in now) { if (!b.Remove(s) && diffs++ < 20) Say("p1 verify: extra " + s); }
                foreach (string s in b.Keys) if (diffs++ < 20) Say("p1 verify: missing " + s);
            }
            int dangling = Dangling(lot);
            Say("p1 verify: lot 0x" + lotId.ToString("X16") + " objects " + now.Count + " (page " + Native.Last(2) + "), census 0x" + have.ToString("X8") + " (page 0x" + want.ToString("X8") + "), dangling " + dangling);
            if (now.Count != (int)Native.Last(2) || have != want) return "FAIL verify census differs (" + diffs + " lines)";
            return dangling == 0 ? "PASS verify objects " + now.Count : "FAIL verify dangling " + dangling;
        }

        // Walks instance fields from the lot's objects (depth 6, 300,000 nodes) and counts game objects that are
        // destroyed or have no proxy: a reference the page brought back to something that no longer exists.
        static int Dangling(Lot lot)
        {
            Dictionary<object, bool> seen = new Dictionary<object, bool>(new ByReference());
            Queue<KeyValuePair<object, int>> q = new Queue<KeyValuePair<object, int>>();
            foreach (GameObject o in lot.GetObjects<GameObject>()) { seen[o] = true; q.Enqueue(new KeyValuePair<object, int>(o, 0)); }
            int bad = 0, nodes = 0;
            while (q.Count > 0 && nodes < 300000)
            {
                KeyValuePair<object, int> e = q.Dequeue(); nodes++;
                object o = e.Key;
                GameObject g = o as GameObject;
                if (g != null)
                {
                    if (g.HasBeenDestroyed || g.Proxy == null) { if (bad++ < 20) Say("p1 verify: dangling " + g.GetType().FullName); continue; }
                    if (e.Value > 0 && (g.LotCurrent != lot || g is Sim)) continue; // outside the page: checked, not walked
                }
                if (e.Value >= 6 || o is Lot || o is SimDescription || o is Household) continue;
                Array arr = o as Array;
                if (arr != null)
                {
                    if (arr.GetType().GetElementType().IsPrimitive || arr.Rank != 1) continue;
                    foreach (object x in arr) Push(q, seen, x, e.Value + 1);
                    continue;
                }
                for (Type t = o.GetType(); t != null && t != typeof(object); t = t.BaseType)
                    foreach (FieldInfo f in t.GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
                    {
                        Type ft = f.FieldType;
                        if (ft.IsPrimitive || ft.IsEnum || ft == typeof(string) || ft.IsPointer) continue;
                        object v = null;
                        try { v = f.GetValue(o); } catch (Exception) { }
                        Push(q, seen, v, e.Value + 1);
                    }
            }
            if (q.Count > 0) Say("p1 verify: dangling walk stopped at " + nodes + " nodes");
            return bad;
        }

        static void Push(Queue<KeyValuePair<object, int>> q, Dictionary<object, bool> seen, object v, int depth)
        {
            if (v == null || v is string || v is Type || v is Delegate || v is MemberInfo || v.GetType().IsPrimitive || v.GetType().IsEnum) return;
            if (v.GetType().IsValueType) { q.Enqueue(new KeyValuePair<object, int>(v, depth)); return; } // boxed struct: walk its fields, never the same box twice
            if (seen.ContainsKey(v)) return;
            seen[v] = true;
            q.Enqueue(new KeyValuePair<object, int>(v, depth));
        }
    }
}
