// Runs native/atlas/terrainopt.h on one case file and writes the result (docs/044 TP-1).
// in:  u32 k, n, count, stride_bytes, flag, budget, cs, cap, then count rows of stride_bytes
// out: n*n u32 slots, then u32 thr, levels, tris, splits, cs, chunk, x0, z0
#include "../../../native/atlas/terrainopt.h"
#include <stdio.h>
#include <stdlib.h>
#include <vector>
int main(int argc, char** argv) {
    if (argc != 3) { fprintf(stderr, "usage: driver in.bin out.bin\n"); return 2; }
    FILE* f = fopen(argv[1], "rb");
    if (!f) return 3;
    uint32_t h[8];
    if (fread(h, 4, 8, f) != 8) return 4;
    const uint32_t k = h[0], n = h[1], count = h[2], stride = h[3];
    std::vector<uint8_t> src((size_t)count * stride);
    if (fread(src.data(), 1, src.size(), f) != src.size()) return 5;
    fclose(f);
    if (!topt::shape_ok(k, n, count)) { fprintf(stderr, "shape\n"); return 6; }
    std::vector<uint32_t> slots((size_t)n * n, 0xDEADBEEFu);
    topt::build(slots.data(), k, n, (const uint16_t*)src.data(), stride, count, h[4] != 0);
    topt::Fields fl{};
    fl.chunk = 0xFFFFFFFFu; fl.x0 = fl.z0 = 0xFFFFFFFFu;
    topt::threshold(slots.data(), n, h[5], h[6], h[7], fl);
    uint32_t o[8] = {fl.thr, fl.levels, fl.tris, fl.splits, fl.cs, fl.chunk, fl.x0, fl.z0};
    FILE* g = fopen(argv[2], "wb");
    if (!g) return 7;
    fwrite(slots.data(), 4, slots.size(), g);
    fwrite(o, 4, 8, g);
    fclose(g);
    return 0;
}
