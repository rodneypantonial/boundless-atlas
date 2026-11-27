using System.Collections.Generic;

namespace Atlas
{
    // Pure part of the lot footprint test (docs/058 §4, G-662, option C lot-only): the four corners of a lot's integer
    // bounds, as native LotCornerAny (rebase.cpp) tests them for the R-9 strip gate and the one-way dropped column, so the
    // script R-9 pre-page and the native gate refuse the same lots. No game types, so tools/selftest/lotseam checks it
    // offline.
    public static class LotFootprint
    {
        // integer bounds { x0, z0, x1, z1 } (x1, z1 exclusive, whole metres) of the lot's corner points: floor of the
        // minimum, ceiling of the maximum, so the box holds any whole-metre rounding of the float bounds [inferred I-058-5:
        // native +0x154..+0x160 is such a rounding of +0x134..+0x150, docs/022 "second copy of the float bounds"]
        public static int[] IntBox(float[] xs, float[] zs)
        {
            float x0 = xs[0], x1 = xs[0], z0 = zs[0], z1 = zs[0];
            for (int i = 1; i < xs.Length; i++) { if (xs[i] < x0) x0 = xs[i]; if (xs[i] > x1) x1 = xs[i]; }
            for (int i = 1; i < zs.Length; i++) { if (zs[i] < z0) z0 = zs[i]; if (zs[i] > z1) z1 = zs[i]; }
            int[] b = new int[4];
            b[0] = (int)System.Math.Floor(x0); b[1] = (int)System.Math.Floor(z0);
            b[2] = (int)System.Math.Ceiling(x1); b[3] = (int)System.Math.Ceiling(z1);
            if (b[2] == b[0]) b[2]++;   // a zero-width box still covers its metre
            if (b[3] == b[1]) b[3]++;
            return b;
        }

        static bool InBox(float[] w, float x, float z) { return x >= w[0] && x < w[1] && z >= w[2] && z < w[3]; }
        // one point of the dropped column: in the window w { x0, x1, z0, z1 } now, out of it after the step
        public static bool Dropped(float[] w, float x, float z, int dx, int dz) { return InBox(w, x, z) && !InBox(w, x + dx, z + dz); }

        // the lot leaves with the step when any of its four corners (x0, z0), (x1 - 1, z0), (x0, z1 - 1), (x1 - 1, z1 - 1)
        // is in the dropped column (native LotCornerAny with the one-way test)
        public static bool Leaving(float[] w, int[] b, int dx, int dz)
        {
            int x1 = b[2] - 1, z1 = b[3] - 1;
            return Dropped(w, b[0], b[1], dx, dz) || Dropped(w, x1, b[1], dx, dz) || Dropped(w, b[0], z1, dx, dz) || Dropped(w, x1, z1, dx, dz);
        }

        // the cells of side `cell` metres the box touches, as (i, j) pairs i + j * 65536: a lot belongs to every one of them
        // and pages as one unit (option C lot-only)
        public static List<int> Cells(int[] b, int cell)
        {
            List<int> l = new List<int>();
            int i0 = FloorDiv(b[0], cell), i1 = FloorDiv(b[2] - 1, cell), j0 = FloorDiv(b[1], cell), j1 = FloorDiv(b[3] - 1, cell);
            for (int j = j0; j <= j1; j++) for (int i = i0; i <= i1; i++) l.Add(i + j * 65536);
            return l;
        }
        // G-666: distance from (px, pz) to the rectangle of the four corners (any order), 0 inside. The corners are sorted
        // by angle around their mean first, so a list in crossed order still gives the rectangle, not its diagonals.
        public static float RectDist(float[] xs, float[] zs, float px, float pz)
        {
            double cx = (xs[0] + xs[1] + xs[2] + xs[3]) / 4.0, cz = (zs[0] + zs[1] + zs[2] + zs[3]) / 4.0;
            int[] o = { 0, 1, 2, 3 };
            double[] a = new double[4];
            for (int i = 0; i < 4; i++) a[i] = System.Math.Atan2(zs[i] - cz, xs[i] - cx);
            System.Array.Sort(a, o);
            bool inside = true; double best = double.MaxValue;
            for (int i = 0; i < 4; i++)
            {
                double x0 = xs[o[i]], z0 = zs[o[i]], x1 = xs[o[(i + 1) % 4]], z1 = zs[o[(i + 1) % 4]];
                double ex = x1 - x0, ez = z1 - z0, wx = px - x0, wz = pz - z0;
                if (ex * wz - ez * wx < 0) inside = false;   // angle order is counter-clockwise: inside is left of every edge
                double len = ex * ex + ez * ez, t = len > 0 ? (wx * ex + wz * ez) / len : 0;
                if (t < 0) t = 0; else if (t > 1) t = 1;
                double dx = px - (x0 + t * ex), dz = pz - (z0 + t * ez), d = dx * dx + dz * dz;
                if (d < best) best = d;
            }
            return inside ? 0f : (float)System.Math.Sqrt(best);
        }

        static int FloorDiv(int a, int d) { int q = a / d; return (a % d != 0 && (a < 0) != (d < 0)) ? q - 1 : q; }
    }
}
