// Offline self-check of native/atlas/pixelcore.h (docs/066 PX-1): the synthetic checks the game runs at boot, plus
// with --lots a lot census (the stitcher's lots.csv: world, quadrant, name, x, y, z, rotation, size_x, size_z,
// status, id; x / z = the corner the lot grows from, docs/004) whose kept lots must all land in the table once.
//   native\atlas\test-pixels\build.cmd [--lots <lots.csv>]
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <string>
#include <vector>
#include "../pixelcore.h"

static int g_checks, g_fails;
static void Chk(bool ok, const char* what) { g_checks++; if (!ok) { g_fails++; printf("FAIL %s\n", what); } }

// one CSV line into fields (double quotes, "" inside a quoted field)
static std::vector<std::string> Fields(const char* s) {
  std::vector<std::string> f(1);
  bool q = false;
  for (; *s && *s != '\n' && *s != '\r'; s++) {
    if (*s == '"') { if (q && s[1] == '"') { f.back() += '"'; s++; } else q = !q; }
    else if (*s == ',' && !q) f.emplace_back();
    else f.back() += *s;
  }
  return f;
}

// PX-1 against a census: every kept lot in the table once, in the pixel of its centre
static void Census(const char* path) {
  FILE* fp = fopen(path, "r");
  if (!fp) { Chk(false, "census file opens"); return; }
  char line[1024];
  std::vector<PxLot> lots;
  int rows = 0, dropped = 0;
  float most = 0;
  bool head = true, ok = true;
  while (fgets(line, sizeof line, fp)) {
    std::vector<std::string> f = Fields(line);
    if (head) { head = false; ok = f.size() == 11 && f[3] == "x" && f[5] == "z" && f[9] == "status" && f[10] == "id"; continue; }
    if (f.size() != 11) continue;
    rows++;
    if (f[9] != "keep") { dropped++; continue; }
    // centre from the corner: x = lot.x + u cos r + v sin r, z = lot.z - u sin r + v cos r (tools/world-stitch.ts lotPoints)
    float x = (float)atof(f[3].c_str()), z = (float)atof(f[5].c_str()), r = (float)atof(f[6].c_str());
    float u = (float)atof(f[7].c_str()) / 2, v = (float)atof(f[8].c_str()) / 2;
    PxLot l = { _strtoui64(f[10].c_str(), NULL, 16), x + u * cosf(r) + v * sinf(r), z - u * sinf(r) + v * cosf(r) };
    lots.push_back(l);
    if (x > most) most = x; if (z > most) most = z;
  }
  fclose(fp);
  Chk(ok, "census header: world,quadrant,name,x,y,z,rotation,size_x,size_z,status,id");
  // bounds: the set's 2048 m region grid (docs/022) around the lots; the census carries no bounds of its own
  float edge = ceilf(most / 2048.0f) * 2048.0f;
  PxTable t; memset(&t, 0, sizeof t);
  int rc = PxBuild(&t, 0, 0, edge, edge, lots.data(), (int)lots.size());
  Chk(rc == 0, "census table built");
  Chk(t.lots == (int)lots.size() && t.skipped == 0, "census: one table entry per kept lot (no id 0, no duplicate id)");
  Chk(t.outside == 0 && t.inside == t.lots, "census: every kept lot's centre inside the bounds");
  int sum = 0, wrong = 0;
  const px_u64* ids;
  for (int p = 0; p < t.w * t.h; p++) {
    int c = PxLotsIn(&t, p, &ids);
    sum += c;
    for (int i = 0; i < c; i++) if (PxLotPixel(&t, ids[i]) != p) wrong++;
  }
  for (const PxLot& l : lots) if (PxLotPixel(&t, l.id) != PxPixelAt(&t, l.x, l.z)) wrong++;
  Chk(sum == t.inside && wrong == 0, "census: pixel lists and lot pixels agree");
  int busy, mostIn; long long bytes;
  PxStats(&t, &busy, &mostIn, &bytes);
  printf("census %s: rows %d, kept %d, dropped %d; bounds %.0f m; pixels %dx%d; lots %d inside %d outside %d skipped %d; busy %d, most %d per pixel, %lld KB\n",
         path, rows, (int)lots.size(), dropped, edge, t.w, t.h, t.lots, t.inside, t.outside, t.skipped, busy, mostIn, bytes / 1024);
  PxFree(&t);
}

// PX-2 replay of viewer tracks. No recorded viewer tracks exist yet (the docs/050 predictor's M-1 replay is synthetic
// too), so the tracks are deterministic synthetic ones on a 4096 m world; every viewer moves at most one pixel per
// update (30 sim ticks), which one pixel of hysteresis must absorb: no flap anywhere. Each update every pixel's tier is
// checked against a breadth-first Chebyshev distance (a second algorithm): TierOf(d - 1) <= tier <= TierOf(d).
struct Viewers { float x[8], z[8]; int n; };
static unsigned g_seed = 12345;
static float Rnd() { g_seed = g_seed * 1103515245u + 12345u; return (float)((g_seed >> 8) & 0xFFFF) / 65535.0f; }  // 0..1

static void Track(const char* name, const PxRingCfg& c, int updates, void (*at)(int u, Viewers* v)) {
  PxTable t; memset(&t, 0, sizeof t);
  PxBuild(&t, 0, 0, 4096, 4096, NULL, 0);
  PxRings r; memset(&r, 0, sizeof r);
  int cells = t.w * t.h, bad = 0, notR0 = 0, changes = 0;
  std::vector<int> dist(cells), queue(cells);
  for (int u = 0; u < updates; u++) {
    Viewers v; v.n = 0; at(u, &v);
    int vx[8], vz[8];
    for (int i = 0; i < v.n; i++) { vx[i] = PxFloor(v.x[i]); vz[i] = PxFloor(v.z[i]); }
    int n = PxRingsUpdate(&r, &t, &c, vx, vz, v.n, 0);
    if (n > 0) changes += n;
    // multi-source breadth-first search, 8 neighbours = Chebyshev distance
    int head = 0, tail = 0;
    for (int p = 0; p < cells; p++) dist[p] = -1;
    for (int i = 0; i < v.n; i++) { int p = vz[i] * t.w + vx[i]; if (dist[p] < 0) { dist[p] = 0; queue[tail++] = p; } }
    while (head < tail) {
      int p = queue[head++], x = p % t.w, z = p / t.w;
      for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
        int nx = x + dx, nz = z + dz;
        if (nx < 0 || nz < 0 || nx >= t.w || nz >= t.h || dist[nz * t.w + nx] >= 0) continue;
        dist[nz * t.w + nx] = dist[p] + 1; queue[tail++] = nz * t.w + nx;
      }
    }
    for (int p = 0; p < cells; p++) {
      int d = dist[p], lo = PxTierOf(&c, d > 0 ? d - 1 : 0), hi = PxTierOf(&c, d);
      if (r.tier[p] < lo || r.tier[p] > hi) bad++;
    }
    for (int i = 0; i < v.n; i++) if (r.tier[vz[i] * t.w + vx[i]] != 0) notR0++;
  }
  char what[160];
  _snprintf(what, sizeof what, "PX-2 track %s: every tier within its Chebyshev ring and one pixel of hysteresis", name); Chk(bad == 0, what);
  _snprintf(what, sizeof what, "PX-2 track %s: no flap", name); Chk(r.flaps == 0, what);
  _snprintf(what, sizeof what, "PX-2 track %s: every viewer pixel R0", name); Chk(notR0 == 0, what);
  printf("track %-8s r2=%-2d updates %d: changes %d flaps %d, last R0 %d R1 %d R2 %d R3 %d\n", name, c.r2, updates, changes, r.flaps, r.count[0], r.count[1], r.count[2], r.count[3]);
  PxRingsFree(&r); PxFree(&t);
}
// a Sim walking east 1.4 m per update, the camera 30 m beside it
static void Walk(int u, Viewers* v) { v->x[0] = 500 + 1.4f * u; v->z[0] = 500; v->x[1] = v->x[0] + 30; v->z[1] = 480; v->n = 2; }
// a car at 25 m per update round a 1600 m square, the camera behind it; a second household Sim at home
static void Drive(int u, Viewers* v) {
  float s = fmodf(25.0f * u, 6400.0f), x, z;
  if (s < 1600) { x = 800 + s; z = 800; } else if (s < 3200) { x = 2400; z = 800 + s - 1600; } else if (s < 4800) { x = 2400 - (s - 3200); z = 2400; } else { x = 800; z = 2400 - (s - 4800); }
  v->x[0] = x; v->z[0] = z; v->x[1] = x - 10; v->z[1] = z - 10; v->x[2] = 1000; v->z[2] = 3000; v->n = 3;
}
// a Sim stepping back and forth across one pixel edge (x 447.5 / 448.5) under the camera: every pixel's distance moves by one, each update
static void Edge(int u, Viewers* v) { v->x[0] = (u & 1) ? 448.5f : 447.5f; v->z[0] = 1000; v->x[1] = 2000; v->z[1] = 2000; v->n = 2; }
// camera jitter within +-40 m of a pixel corner, three household Sims on random walks of at most 30 m per update
static void Jitter(int u, Viewers* v) {
  static float sx[3], sz[3];
  if (u == 0) { sx[0] = 1500; sz[0] = 1500; sx[1] = 2600; sz[1] = 2100; sx[2] = 3000; sz[2] = 3500; }
  for (int i = 0; i < 3; i++) {
    sx[i] += (Rnd() - 0.5f) * 60; sz[i] += (Rnd() - 0.5f) * 60;
    if (sx[i] < 0) sx[i] = 0; if (sz[i] < 0) sz[i] = 0; if (sx[i] > 4095) sx[i] = 4095; if (sz[i] > 4095) sz[i] = 4095;
    v->x[i + 1] = sx[i]; v->z[i + 1] = sz[i];
  }
  v->x[0] = 2048 + (Rnd() - 0.5f) * 80; v->z[0] = 2048 + (Rnd() - 0.5f) * 80; v->n = 4;
}
// the camera panning back and forth over 1000 m at 25 m per update, the household at home
static void Pan(int u, Viewers* v) { int k = u % 80; v->x[0] = 1000 + 25.0f * (k < 40 ? k : 80 - k); v->z[0] = 1200; v->x[1] = 900; v->z[1] = 900; v->n = 2; }

int main(int argc, char** argv) {
  PxSelfCheck(Chk);
  PxRingCfg c = { 6, 9, 0 }, c3 = { 6, 9, 20 };
  Track("walk", c, 1500, Walk);
  Track("drive", c, 600, Drive);
  Track("drive", c3, 600, Drive);
  Track("edge", c, 300, Edge);
  Track("jitter", c, 600, Jitter);
  Track("pan", c, 400, Pan);
  for (int i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], "--lots")) Census(argv[++i]);
  printf("pixel core self-check: %s %d checks, %d failed\n", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
