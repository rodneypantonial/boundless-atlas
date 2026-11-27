using System;
using System.Collections.Generic;
using Atlas;

// Offline self-check of mods/atlas/src/LotFootprint.cs (docs/058 §4, G-662, option C lot-only): the script R-9 pre-page
// tests a lot by the four corners of its footprint, as native LotCornerAny does. The one-way cases are the ones of
// native SelfCheckLotFoot (rebase.cpp), so both halves refuse the same lots. Window [0, 1024)^2.
static class LotSeamTest
{
    static int sChecks, sFails;
    static void Check(bool ok, string what) { sChecks++; if (!ok) { sFails++; Console.WriteLine("FAIL " + what); } }

    struct Case { public float ox, oz; public int x0, z0, x1, z1, dx, dz; public bool leaves; public string what; }
    static Case C(float ox, float oz, int x0, int z0, int x1, int z1, int dx, int dz, bool leaves, string what)
    {
        Case c; c.ox = ox; c.oz = oz; c.x0 = x0; c.z0 = z0; c.x1 = x1; c.z1 = z1; c.dx = dx; c.dz = dz; c.leaves = leaves; c.what = what; return c;
    }

    static bool Near(float a, float b) { return Math.Abs(a - b) < 1e-3f; }

    static int Main()
    {
        float[] w = { 0f, 1024f, 0f, 1024f };
        Case[] k = {   // = rebase.cpp SelfCheckLotFoot
            C(300, 400, 250, 390, 320, 420, -256, 0, true, "origin stays, two corners in the dropped column: leaves"),
            C(300, 400, 290, 390, 320, 420, -256, 0, false, "footprint all in the staying cells: stays"),
            C(300, 400, 250, 390, 256, 420, -256, 0, true, "last metre x1 - 1 = 255 in the dropped column: leaves"),
            C(300, 400, 256, 390, 320, 420, -256, 0, false, "touching the line (x0 = 256) is not crossing it"),
            C(290, 5, 200, -10, 300, 20, -256, 0, true, "over the low z edge, only corner (x0, z1) leaves"),
            C(290, 1015, 200, 1010, 300, 1040, -256, 0, true, "over the high z edge, only corner (x0, z0) leaves"),
            C(720, 5, 700, -10, 800, 20, 256, 0, true, "over the low z edge, only corner (x1, z1) leaves"),
            C(720, 1015, 700, 1010, 800, 1040, 256, 0, true, "over the high z edge, only corner (x1, z0) leaves"),
            C(400, 300, 390, 250, 420, 320, 0, -256, true, "z step, a corner row in the dropped row: leaves"),
        };
        foreach (Case c in k)
        {
            int[] b = { c.x0, c.z0, c.x1, c.z1 };
            Check(LotFootprint.Leaving(w, b, c.dx, c.dz) == c.leaves, c.what);
        }
        // the G-662 miss: origin and centre stay, so the old test lets the lot through while the native gate refuses it
        { int[] b = { 250, 390, 320, 420 };
          Check(!LotFootprint.Dropped(w, 300, 400, -256, 0) && !LotFootprint.Dropped(w, 285, 405, -256, 0) && LotFootprint.Leaving(w, b, -256, 0),
              "G-662: origin and centre stay, a corner leaves: only the footprint test sees it"); }

        // integer box from the corner points: floor of the minimum, ceiling of the maximum
        { int[] b = LotFootprint.IntBox(new float[] { 250.4f, 319.6f, 319.6f, 250.4f }, new float[] { 390.2f, 390.2f, 419.9f, 419.9f });
          Check(b[0] == 250 && b[1] == 390 && b[2] == 320 && b[3] == 420, "int box: floor min, ceil max"); }
        { double r = Math.PI / 4, cs = Math.Cos(r), sn = Math.Sin(r); float[] xs = new float[4], zs = new float[4];   // a 64 x 64 lot turned 45 degrees at (300, 400)
          int[,] uv = { { 0, 0 }, { 64, 0 }, { 64, 64 }, { 0, 64 } };
          for (int i = 0; i < 4; i++) { xs[i] = (float)(300 + uv[i, 0] * cs + uv[i, 1] * sn); zs[i] = (float)(400 - uv[i, 0] * sn + uv[i, 1] * cs); }
          int[] b = LotFootprint.IntBox(xs, zs);
          Check(b[0] == 300 && b[2] == 391 && b[1] == 354 && b[3] == 446, "int box of a rotated lot: the turned rectangle's whole-metre box (90.5 m side)"); }
        { int[] b = LotFootprint.IntBox(new float[] { 10f, 10f, 10f, 10f }, new float[] { 5f, 5f, 5f, 5f });
          Check(b[2] == 11 && b[3] == 6, "int box: a degenerate lot still covers its metre"); }

        // cells: a lot belongs to every 256 m cell it touches (one unit)
        { List<int> c = LotFootprint.Cells(new int[] { 290, 390, 320, 420 }, 256);
          Check(c.Count == 1 && c[0] == 1 + 65536, "cells: a lot inside one cell has that cell only"); }
        { List<int> c = LotFootprint.Cells(new int[] { 200, 390, 300, 420 }, 256);
          Check(c.Count == 2 && c.Contains(0 + 65536) && c.Contains(1 + 65536), "cells: a lot over x 256 belongs to both cells"); }
        { List<int> c = LotFootprint.Cells(new int[] { 200, 200, 300, 300 }, 256);
          Check(c.Count == 4, "cells: a lot over a cell corner belongs to all four"); }
        { List<int> c = LotFootprint.Cells(new int[] { 200, 390, 256, 420 }, 256);
          Check(c.Count == 1 && c[0] == 0 + 65536, "cells: touching the line from below (x1 = 256 exclusive) stays one cell"); }
        { List<int> c = LotFootprint.Cells(new int[] { -10, 0, 10, 10 }, 256);
          Check(c.Count == 2 && c.Contains(-1) && c.Contains(0), "cells: negative coordinates floor (cell -1)"); }

        // G-666: distance to the lot rectangle (PagedLots.Dist with [PagedLots] LotRect=1)
        { float[] xs = { 0, 64, 64, 0 }, zs = { 0, 0, 64, 64 };
          Check(LotFootprint.RectDist(xs, zs, 10, 10) == 0f, "rect: a point inside is at 0");
          Check(Near(LotFootprint.RectDist(xs, zs, 100, 32), 36f), "rect: beside the far edge, 36 m (the corner reading says 106)");
          Check(Near(LotFootprint.RectDist(xs, zs, -3, -4), 5f), "rect: off the corner, 5 m");
          Check(Near(LotFootprint.RectDist(xs, zs, -10, 32), 10f), "rect: beside the edge from corner 3 back to corner 0, 10 m");
          float[] cx = { 0, 64, 64, 0 }, cz = { 0, 64, 0, 64 };   // crossed order: diagonals if taken as listed
          Check(LotFootprint.RectDist(cx, cz, 10, 20) == 0f && Near(LotFootprint.RectDist(cx, cz, 100, 32), 36f), "rect: corners in crossed order still give the rectangle"); }
        { double r = Math.PI / 4, cs = Math.Cos(r), sn = Math.Sin(r); float[] xs = new float[4], zs = new float[4];   // the 45 degree 64 m lot at (300, 400)
          int[,] uv = { { 0, 0 }, { 64, 0 }, { 64, 64 }, { 0, 64 } };
          for (int i = 0; i < 4; i++) { xs[i] = (float)(300 + uv[i, 0] * cs + uv[i, 1] * sn); zs[i] = (float)(400 - uv[i, 0] * sn + uv[i, 1] * cs); }
          Check(LotFootprint.RectDist(xs, zs, 345.25f, 400f) == 0f, "rect: the turned lot's centre is inside");
          Check(Near(LotFootprint.RectDist(xs, zs, 500f, 400f), (float)(500 - 300 - 128 * cs)), "rect: east of the turned lot, to its far corner");
          // household rule: never farther than the corner lot.Position, so a FarM refusal can only get stricter
          Random g = new Random(58); bool never = true;
          for (int i = 0; i < 2000; i++) { float px = (float)(g.NextDouble() * 1000), pz = (float)(g.NextDouble() * 1000);
            double d0 = Math.Sqrt((px - xs[0]) * (px - xs[0]) + (pz - zs[0]) * (pz - zs[0])); if (LotFootprint.RectDist(xs, zs, px, pz) > d0 + 1e-3) never = false; }
          Check(never, "rect: 2000 points, never farther than the corner"); }

        Console.WriteLine("lotseam self-check: " + (sFails == 0 ? "PASS" : "FAIL") + " (" + sChecks + " checks, " + sFails + " failed)");
        return sFails == 0 ? 0 : 1;
    }
}
