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

int main(int argc, char** argv) {
  PxSelfCheck(Chk);
  for (int i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], "--lots")) Census(argv[++i]);
  printf("pixel core self-check: %s %d checks, %d failed\n", g_fails ? "FAIL" : "PASS", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
