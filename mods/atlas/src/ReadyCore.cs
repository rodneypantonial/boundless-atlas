namespace Atlas
{
    // Pure part of the registration-complete wait (AtlasNative.Decided, docs/031 §16.2): which native Ready bit a group
    // needs before "not registered" counts as off, the pacing of the Registered probe and the in-world timeout. No game
    // types, so tools/selftest/ready checks it offline.
    public static class ReadyCore
    {
        // Registered(0) bits (atlas.cpp IcReady): 1 = no counted boot thread runs (the groups outside the patch registry are
        // final), 2 = that, and the registry released or stood down (every group is final)
        public const int kBitUnheld = 1, kBitAll = 2;
        public const int kProbeNames = 8;       // Registered, Registered1..7 (atlas.cpp kIcProbeNames): one try per name
        public const int kProbeGapMs = 1000;    // one probe try per second at most, so early asks cannot spend all names
        public const int kTimeoutMs = 120000;   // in-world wait after world load finished, then the group counts as off

        // Groups whose boot thread starts at the patch registry's release ([PagedLots] Oop=1: world load start; atlas.cpp):
        // freeze 4, rebase 5, rings 6, seed 7, place 10, far desc 11 (fardesc.cpp FdInstall), long route 13 (its icall boot
        // starts inside AtlasLongRouteInstall). The others (log, p1, oop, born, reader, stream, houseboat) start in DllMain
        // or the static starters. Until 0.3.20 11 and 13 were missing here: with Oop=1 they were decided off at bit 1.
        public static bool Held(int group) { return group == 4 || group == 5 || group == 6 || group == 7 || group == 10 || group == 11 || group == 13; }

        // Lines said before the log call is registered (docs/031 §16.2): kept in order, written by the first Say or Pump
        // that finds the log call, so a boot that ran too early still leaves its line. Capped; the rest are counted.
        public const int kEarlyMax = 64;
        public sealed class EarlyLines
        {
            readonly System.Collections.Generic.List<string> mLines = new System.Collections.Generic.List<string>();
            public int Dropped;
            public int Count { get { return mLines.Count; } }
            public void Add(string line) { if (mLines.Count < kEarlyMax) mLines.Add(line); else Dropped++; }
            // Every kept line once, in order, then the summary line (null when nothing was kept or dropped).
            public string[] Take(out string summary)
            {
                string[] r = mLines.ToArray();
                summary = r.Length + Dropped == 0 ? null : "atlas:ready " + r.Length + " early lines written late (said before the log call was registered)" + (Dropped > 0 ? ", " + Dropped + " dropped over " + kEarlyMax : "");
                mLines.Clear(); Dropped = 0;
                return r;
            }
        }

        // True: the group's state will not change any more (its flag is set, or the bit it needs says no boot can set it).
        public static bool Decided(bool has, int readyBits, int group)
        {
            return has || (readyBits & (Held(group) ? kBitAll : kBitUnheld)) != 0;
        }

        // A probe try is due: names left, and the first try or a second since the last one (TickCount wraps: unchecked).
        public static bool ProbeDue(int tries, int lastMs, int nowMs)
        {
            return tries < kProbeNames && (tries == 0 || unchecked(nowMs - lastMs) >= kProbeGapMs);
        }

        // worldMs: TickCount at world load finished, 0 outside a world (no timeout runs in the menus or during a load).
        public static bool TimedOut(int worldMs, int nowMs)
        {
            return worldMs != 0 && unchecked(nowMs - worldMs) >= kTimeoutMs;
        }

        // One step of a world event handler (docs/052 §4.1). EA calls a world event as one multicast delegate with no try
        // (SimIFace World.OnWorldLoadFinished), so a handler that throws, or whose method fails to compile, skips every
        // handler after it. Each step runs through its own delegate inside its own try, so it stops only itself.
        // Returns null, or the text naming the step and the exception.
        public delegate void Step();
        public static string Guard(string what, Step step)
        {
            System.Exception e;
            return Guard(what, step, out e);
        }
        public static string Guard(string what, Step step, out System.Exception thrown)
        {
            thrown = null;
            try { step(); return null; }
            catch (System.Exception e) { thrown = e; return what + " threw " + e.GetType().Name + ": " + e.Message; }
        }

        // A step that failed because a class could not load or initialise: "atlas:script init failed: <type> (step
        // <what>): <inner type>: <message>", else null (an ordinary throw keeps the Guard line).
        public static string InitFailText(string what, System.Exception e)
        {
            for (System.Exception x = e; x != null; x = x.InnerException)
            {
                string type = null;
                System.TypeInitializationException ti = x as System.TypeInitializationException;
                System.TypeLoadException tl = x as System.TypeLoadException;
                if (ti != null) type = ti.TypeName;
                else if (tl != null) type = tl.TypeName;
                else continue;
                System.Exception inner = x.InnerException ?? x;
                string m = inner.Message ?? "";
                if (m.Length > 200) m = m.Substring(0, 200);
                return "atlas:script init failed: " + (string.IsNullOrEmpty(type) ? "?" : type) + " (step " + what + "): " + inner.GetType().Name + ": " + m;
            }
            return null;
        }

        // The fallback start (docs/052 §4.1): for each task that is not running, its Start runs (guarded); a Start that
        // leaves its task off (switch off, group missing) is not listed. Returns the names now running ("" none) and
        // the Guard texts of the Starts that threw (null none). Running tasks are never restarted.
        public delegate bool Check();

        // "Ran in this world" for a once-per-world load step (docs/052 §4.1): kept against the world's own object (the
        // world lot, a new object at every load), not a bool, so a world whose quit and load-start handlers were both cut
        // still counts as new. Weak: never keeps a quit world alive. A null world (not known) never counts as ran.
        public sealed class OncePerWorld
        {
            System.WeakReference mWorld;
            public bool Ran(object world) { return world != null && mWorld != null && ReferenceEquals(mWorld.Target, world); }
            public void Mark(object world) { mWorld = world == null ? null : new System.WeakReference(world); }
            public void Clear() { mWorld = null; }
        }
        // The steps Instantiator.Fallback runs, in this order (its Check and Step arrays follow it): every task start and
        // every once-per-world load step of the load-finished handler that a cut multicast would skip.
        public static readonly string[] kFallback = { "p1 task", "rings task", "rebase task", "long route task", "houseboat" };
        public static string StartMissing(string[] names, Check[] running, Step[] start, out string errors)
        {
            string started = "", errs = null;
            for (int i = 0; i < names.Length; i++)
            {
                bool was;
                try { was = running[i](); } catch (System.Exception) { was = false; }
                if (was) continue;
                string e = Guard(names[i], start[i]);
                if (e != null) { errs = errs == null ? e : errs + "; " + e; continue; }
                bool now;
                try { now = running[i](); } catch (System.Exception) { now = false; }
                if (now) started = started.Length == 0 ? names[i] : started + ", " + names[i];
            }
            errors = errs;
            return started;
        }
    }
}
