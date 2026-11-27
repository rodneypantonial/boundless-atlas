// M-1 offline replay (docs/050 §5.3): viewer tracks through two page-in policies on one loader, per second.
//   reactive = Born.Tick today: one page-in at a time, first lot (by id) within FarM of a household Sim or the camera
//   predict  = Predict.cs: the same reactive reasons first (ordered by the planner), else the planner's head lot inside
//              the horizon when the speculative budget allows
// A lot is needed when a household-kind viewer is within NeedM of it (it must be live: a miss is a household wait) or
// when it is in the camera's view within CamM (a miss is imposter time). Page-in wall time per lot comes from the lot
// file (seconds at loader A's budget). Synthetic scenarios are built in; --tracks / --lots read recorded ones.
//   predict-replay.exe [--tracks t.csv --lots l.csv] [--dump dir] [--horizon s] [--check]
// Track rows: t,id,kind,x,z,routing,destX,destZ,remaining,speed,vx,vz,viewX,viewZ,headLot (kind 0 selected, 1 household,
// 2 unknown scope, 3 camera; headLot hex, 0 none). Lot rows: id(hex),x,z,seconds.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;
using Atlas;

static class Replay
{
    const float FarM = 250f, NeedM = 150f, CamM = 250f, Reach = 150f;
    static readonly CultureInfo Inv = CultureInfo.InvariantCulture;

    sealed class Row { public int T, Id, Kind; public float X, Z, DestX, DestZ, Remaining, Speed, Vx, Vz, ViewX, ViewZ; public bool Routing; public ulong Head; }
    sealed class LotDef { public ulong Id; public float X, Z, Cost; }
    sealed class Result { public string Name; public int PageIns, Wasted, HhMisses, CamMisses, Peak; public float HhWaitS, CamImposterS; }

    // ---- synthetic world and scenarios ----

    // a 2048 m town: lots on a grid (spacing m), a share of them dense (docs/050 §5.2 middle values: 0.5 s ordinary, 3 s dense)
    static List<LotDef> Town(int seed, float spacing, double denseShare)
    {
        Random rng = new Random(seed);
        List<LotDef> lots = new List<LotDef>();
        ulong id = 0x100;
        int n = (int)(2000 / spacing) + 1;
        for (int gx = 0; gx < n; gx++)
            for (int gz = 0; gz < n; gz++)
            {
                if (rng.NextDouble() < 0.3) continue;
                LotDef l = new LotDef(); l.Id = id++; l.X = 64 + gx * spacing; l.Z = 64 + gz * spacing;
                l.Cost = rng.NextDouble() < denseShare ? 3.0f : 0.5f;
                if (Math.Abs(l.X - 160) < 60 && Math.Abs(l.Z - 160) < 60) continue;   // home stays resident
                lots.Add(l);
            }
        return lots;
    }

    static LotDef Nearest(List<LotDef> lots, float x, float z)
    {
        LotDef b = null; float bd = float.MaxValue;
        foreach (LotDef l in lots) { float d = (l.X - x) * (l.X - x) + (l.Z - z) * (l.Z - z); if (d < bd) { bd = d; b = l; } }
        return b;
    }

    static Row R(int t, int id, int kind, float x, float z) { Row r = new Row(); r.T = t; r.Id = id; r.Kind = kind; r.X = x; r.Z = z; return r; }

    // a Sim leg: stays at (ax, az) until depart, then moves straight at speed to (bx, bz) with path factor f
    static void Leg(List<Row> rows, int id, int kind, int from, int to, float ax, float az, float bx, float bz, int depart, float speed, float f, ulong head, int headFrom, bool camera)
    {
        float len = (float)Math.Sqrt((bx - ax) * (bx - ax) + (bz - az) * (bz - az)), path = len * f;
        for (int t = from; t < to; t++)
        {
            float gone = t < depart ? 0f : Math.Min(path, (t - depart) * speed), k = path > 0 ? gone / path : 1f;
            float x = ax + (bx - ax) * k, z = az + (bz - az) * k;
            Row r = R(t, id, kind, x, z);
            r.Routing = t >= depart && gone < path; r.DestX = bx; r.DestZ = bz; r.Remaining = path - gone; r.Speed = speed;
            r.Head = t >= headFrom ? head : 0;
            rows.Add(r);
            if (camera)
            {
                Row c = R(t, 99, PredictCore.kCamera, x, z);
                if (r.Routing && len > 0) { c.Vx = (bx - ax) / len * speed; c.Vz = (bz - az) / len * speed; c.ViewX = (bx - ax) / len; c.ViewZ = (bz - az) / len; }
                rows.Add(c);
            }
        }
    }

    static List<Row> Scenario(string name, List<LotDef> lots)
    {
        List<Row> rows = new List<Row>();
        if (name == "drive" || name == "dense-drive")
        {
            LotDef t1 = Nearest(lots, 1800, 1500), t2 = Nearest(lots, 700, 1900);
            // head target known at t=30, departs by car at t=90, path 1.2 x the line; then walks to t2 at t=300
            Leg(rows, 1, PredictCore.kSelected, 0, 300, 160, 160, t1.X, t1.Z, 90, PredictCore.kCar, 1.2f, t1.Id, 30, true);
            Leg(rows, 1, PredictCore.kSelected, 300, 900, t1.X, t1.Z, t2.X, t2.Z, 330, PredictCore.kWalk, 1.1f, t2.Id, 300, true);
            Leg(rows, 2, PredictCore.kHousehold, 0, 900, 160, 170, 160, 170, 99999, 0, 1, 0, 0, false);
        }
        else if (name == "walk-queue")
        {
            LotDef t1 = Nearest(lots, 520, 300);
            Leg(rows, 1, PredictCore.kSelected, 0, 600, 160, 160, t1.X, t1.Z, 120, PredictCore.kWalk, 1.15f, t1.Id, 10, true);
            Leg(rows, 2, PredictCore.kHousehold, 0, 600, 165, 160, 165, 160, 99999, 0, 1, 0, 0, false);
        }
        else // camera-pan: Sims at home, the camera flies out and back at 25 m/s
        {
            Leg(rows, 1, PredictCore.kSelected, 0, 400, 160, 160, 160, 160, 99999, 0, 1, 0, 0, false);
            for (int t = 0; t < 400; t++)
            {
                float k = t < 60 ? 0 : t < 140 ? (t - 60) / 80f : t < 200 ? 1 : t < 280 ? 1 - (t - 200) / 80f : 0;
                Row c = R(t, 99, PredictCore.kCamera, 160 + 1800 * k, 160 + 1200 * k);
                float dir = t >= 60 && t < 140 ? 1 : t >= 200 && t < 280 ? -1 : 0;
                c.Vx = dir * 1800 / 80f; c.Vz = dir * 1200 / 80f;
                if (dir != 0) { float n = (float)Math.Sqrt(c.Vx * c.Vx + c.Vz * c.Vz); c.ViewX = c.Vx / n; c.ViewZ = c.Vz / n; }
                rows.Add(c);
            }
        }
        return rows;
    }

    // ---- the run ----

    static PredictCore.Viewer V(Row r)
    {
        PredictCore.Viewer v = new PredictCore.Viewer();
        v.Id = r.Id; v.Kind = r.Kind; v.X = r.X; v.Z = r.Z; v.Routing = r.Routing; v.DestX = r.DestX; v.DestZ = r.DestZ;
        v.Remaining = r.Remaining; v.Speed = r.Speed; v.Vx = r.Vx; v.Vz = r.Vz; v.ViewX = r.ViewX; v.ViewZ = r.ViewZ;
        return v;
    }
    static float D(Row r, LotDef l) { return (float)Math.Sqrt((r.X - l.X) * (r.X - l.X) + (r.Z - l.Z) * (r.Z - l.Z)); }

    static Result Run(string name, List<Row> rows, List<LotDef> lots, bool predict, float horizon)
    {
        Result res = new Result(); res.Name = name;
        SortedDictionary<int, List<Row>> byT = new SortedDictionary<int, List<Row>>();
        foreach (Row r in rows) { List<Row> l; if (!byT.TryGetValue(r.T, out l)) byT[r.T] = l = new List<Row>(); l.Add(r); }
        Dictionary<ulong, LotDef> pending = new Dictionary<ulong, LotDef>();
        Dictionary<ulong, bool> live = new Dictionary<ulong, bool>(), needed = new Dictionary<ulong, bool>();
        // lots within FarM of a viewer at the first second are live from the world load (born paged skips only far lots)
        List<Row> first = byT.Count > 0 ? byT[rows[0].T] : new List<Row>();
        foreach (LotDef l in lots)
        {
            bool atStart = false;
            foreach (Row r in first) if (D(r, l) < FarM) atStart = true;
            if (atStart) live[l.Id] = needed[l.Id] = true; else pending[l.Id] = l;
        }
        Dictionary<ulong, float> waitStart = new Dictionary<ulong, float>();
        PredictCore.Planner planner = new PredictCore.Planner();
        PredictCore.Budget budget = new PredictCore.Budget();
        LotDef inFlight = null; float left = 0; bool hurried = false;
        foreach (KeyValuePair<int, List<Row>> step in byT)
        {
            int t = step.Key;
            // the loader works one second; a household wait hurries (finish-now = four times the budget, docs/050 §3.3)
            if (inFlight != null)
            {
                left -= hurried ? 4f : 1f;
                if (left <= 0) { live[inFlight.Id] = true; pending.Remove(inFlight.Id); inFlight = null; hurried = false; }
            }
            // needs and misses
            int open = 0;
            foreach (LotDef l in lots)
            {
                bool hh = false, cam = false;
                foreach (Row r in step.Value)
                {
                    if (r.Kind == PredictCore.kCamera) { if (PredictCore.InView(V(r), l.X, l.Z, CamM)) cam = true; }
                    else if (D(r, l) < NeedM) hh = true;
                }
                if (!hh && !cam) continue;
                needed[l.Id] = true;
                if (live.ContainsKey(l.Id)) continue;
                if (hh)
                {
                    if (!waitStart.ContainsKey(l.Id)) { waitStart[l.Id] = t; res.HhMisses++; }
                    res.HhWaitS += 1f;
                    if (inFlight == l) hurried = true;
                }
                else { res.CamImposterS += 1f; if (!waitStart.ContainsKey(~l.Id)) { waitStart[~l.Id] = t; res.CamMisses++; } } // camera misses keyed by ~id
            }
            foreach (LotDef l in lots) if (live.ContainsKey(l.Id) && !needed.ContainsKey(l.Id)) open++;
            res.Peak = Math.Max(res.Peak, open);
            if (inFlight != null) continue;
            // reactive reasons (Born.Tick): household or camera within FarM
            List<LotDef> reactive = new List<LotDef>();
            foreach (LotDef l in pending.Values)
                foreach (Row r in step.Value) if (D(r, l) < FarM) { reactive.Add(l); break; }
            LotDef next = null;
            bool household = false;
            if (!predict) { reactive.Sort(delegate(LotDef a, LotDef b) { return a.Id.CompareTo(b.Id); }); if (reactive.Count > 0) next = reactive[0]; }
            else
            {
                planner.Begin();
                foreach (Row r in step.Value)
                {
                    planner.View(V(r), r.Head);
                    if (r.Head != 0 && pending.ContainsKey(r.Head))
                    {
                        LotDef h = pending[r.Head];
                        float eta = r.Routing ? PredictCore.Eta(r.Remaining, r.Speed) : PredictCore.kQueuedAheadS + D(r, h) / Math.Max(PredictCore.kWalk, r.Speed);
                        planner.Want(r.Id, r.Head, eta);
                    }
                }
                foreach (LotDef l in pending.Values) planner.Add(l.Id, l.X, l.Z);
                List<PredictCore.Pick> plan = planner.Plan(Reach, CamM, horizon);
                Dictionary<ulong, int> rank = new Dictionary<ulong, int>();
                for (int i = 0; i < plan.Count; i++) rank[plan[i].Id] = i;
                reactive.Sort(delegate(LotDef a, LotDef b)
                {
                    int ra = rank.ContainsKey(a.Id) ? rank[a.Id] : int.MaxValue, rb = rank.ContainsKey(b.Id) ? rank[b.Id] : int.MaxValue;
                    return ra != rb ? ra.CompareTo(rb) : a.Id.CompareTo(b.Id);
                });
                if (reactive.Count > 0) { next = reactive[0]; household = true; }
                else if (plan.Count > 0 && budget.AllowSpeculative(t * 1000L, false)) next = pending[plan[0].Id];
            }
            if (next != null) { inFlight = next; left = next.Cost; res.PageIns++; hurried = household && waitStart.ContainsKey(next.Id); }
        }
        foreach (ulong id in live.Keys) if (!needed.ContainsKey(id)) res.Wasted++;
        return res;
    }

    // ---- files ----

    static List<Row> ReadTracks(string path)
    {
        List<Row> rows = new List<Row>();
        foreach (string line in File.ReadAllLines(path))
        {
            if (line.Length == 0 || line[0] == '#' || line.StartsWith("t,")) continue;
            string[] f = line.Split(',');
            if (f.Length < 15) throw new FormatException("track row needs 15 fields: " + line);
            Row r = new Row();
            r.T = int.Parse(f[0], Inv); r.Id = int.Parse(f[1], Inv); r.Kind = int.Parse(f[2], Inv); r.X = F(f[3]); r.Z = F(f[4]); r.Routing = f[5] == "1";
            r.DestX = F(f[6]); r.DestZ = F(f[7]); r.Remaining = F(f[8]); r.Speed = F(f[9]); r.Vx = F(f[10]); r.Vz = F(f[11]); r.ViewX = F(f[12]); r.ViewZ = F(f[13]);
            r.Head = ulong.Parse(f[14], NumberStyles.HexNumber, Inv);
            rows.Add(r);
        }
        return rows;
    }
    static List<LotDef> ReadLots(string path)
    {
        List<LotDef> lots = new List<LotDef>();
        foreach (string line in File.ReadAllLines(path))
        {
            if (line.Length == 0 || line[0] == '#' || line.StartsWith("id,")) continue;
            string[] f = line.Split(',');
            LotDef l = new LotDef(); l.Id = ulong.Parse(f[0], NumberStyles.HexNumber, Inv); l.X = F(f[1]); l.Z = F(f[2]); l.Cost = F(f[3]);
            lots.Add(l);
        }
        return lots;
    }
    static float F(string s) { return float.Parse(s, Inv); }
    static string S(float v) { return v.ToString("0.###", Inv); }
    static void Dump(string dir, string name, List<Row> rows, List<LotDef> lots)
    {
        Directory.CreateDirectory(dir);
        StringBuilder b = new StringBuilder("t,id,kind,x,z,routing,destX,destZ,remaining,speed,vx,vz,viewX,viewZ,headLot\n");
        foreach (Row r in rows)
            b.Append(r.T).Append(',').Append(r.Id).Append(',').Append(r.Kind).Append(',').Append(S(r.X)).Append(',').Append(S(r.Z)).Append(',').Append(r.Routing ? 1 : 0).Append(',')
             .Append(S(r.DestX)).Append(',').Append(S(r.DestZ)).Append(',').Append(S(r.Remaining)).Append(',').Append(S(r.Speed)).Append(',').Append(S(r.Vx)).Append(',')
             .Append(S(r.Vz)).Append(',').Append(S(r.ViewX)).Append(',').Append(S(r.ViewZ)).Append(',').Append(r.Head.ToString("X")).Append('\n');
        File.WriteAllText(Path.Combine(dir, name + "-tracks.csv"), b.ToString());
        StringBuilder c = new StringBuilder("id,x,z,seconds\n");
        foreach (LotDef l in lots) c.Append(l.Id.ToString("X")).Append(',').Append(S(l.X)).Append(',').Append(S(l.Z)).Append(',').Append(S(l.Cost)).Append('\n');
        File.WriteAllText(Path.Combine(dir, name + "-lots.csv"), c.ToString());
    }

    static void Print(Result a, string policy)
    {
        Console.WriteLine(string.Format(Inv, "{0,-11} {1,-8} pageins {2,3} wasted {3,3} hh-misses {4,3} hh-wait {5,6:0} s camera-misses {6,3} imposter {7,6:0} s peak-unneeded {8,3}",
            a.Name, policy, a.PageIns, a.Wasted, a.HhMisses, a.HhWaitS, a.CamMisses, a.CamImposterS, a.Peak));
    }

    static int Main(string[] args)
    {
        string tracks = null, lotsFile = null, dump = null; float horizon = 30; bool check = false;
        for (int i = 0; i < args.Length; i++)
        {
            if (args[i] == "--tracks") tracks = args[++i];
            else if (args[i] == "--lots") lotsFile = args[++i];
            else if (args[i] == "--dump") dump = args[++i];
            else if (args[i] == "--horizon") horizon = F(args[++i]);
            else if (args[i] == "--check") check = true;
        }
        int fails = 0;
        if (tracks != null)
        {
            List<LotDef> lots = ReadLots(lotsFile);
            List<Row> rows = ReadTracks(tracks);
            Print(Run(Path.GetFileNameWithoutExtension(tracks), rows, lots, false, horizon), "reactive");
            Print(Run(Path.GetFileNameWithoutExtension(tracks), rows, lots, true, horizon), "predict");
            return 0;
        }
        foreach (string name in new string[] { "drive", "dense-drive", "walk-queue", "camera-pan" })
        {
            List<LotDef> town = name == "dense-drive" ? Town(1127, 64f, 0.6) : Town(1127, 96f, 0.15);   // dense-drive: a downtown
            List<Row> rows = Scenario(name, town);
            if (dump != null)
            {
                Dump(dump, name, rows, town);
                List<Row> back = ReadTracks(Path.Combine(dump, name + "-tracks.csv"));      // the file format round-trips
                if (back.Count != rows.Count) { Console.WriteLine("FAIL " + name + ": track file round trip"); fails++; }
                rows = back;
            }
            Result re = Run(name, rows, town, false, horizon), pr = Run(name, rows, town, true, horizon);
            Print(re, "reactive"); Print(pr, "predict");
            if (!check) continue;
            if (pr.HhMisses > re.HhMisses) { Console.WriteLine("FAIL " + name + ": predict has more household misses"); fails++; }
            if (pr.HhWaitS > re.HhWaitS) { Console.WriteLine("FAIL " + name + ": predict waits longer for household lots"); fails++; }
            if (name == "dense-drive" && !(pr.HhWaitS < re.HhWaitS)) { Console.WriteLine("FAIL dense-drive: predict does not cut the household wait"); fails++; }
            if (!(pr.CamImposterS < re.CamImposterS)) { Console.WriteLine("FAIL " + name + ": predict does not cut the imposter time"); fails++; }
        }
        if (check) Console.WriteLine("predict replay self-check: " + (fails == 0 ? "PASS" : "FAIL") + ", " + fails + " failed");
        return fails == 0 ? 0 : 1;
    }
}
