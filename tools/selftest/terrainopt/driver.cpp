// Runs native/atlas/terrainopt.h on one case file and writes the result (docs/044 TP-1).
// in:  u32 k, n, count, stride_bytes, flag, budget, cs, cap, then count rows of stride_bytes
// out: n*n u32 slots, then u32 thr, levels, tris, splits, cs, chunk, x0, z0
#include "../../../native/atlas/terrainopt.h"
#include <stdio.h>
#include <stdlib.h>
#include <vector>
#include <chrono>
#include <string.h>
// --bench <count>: synthetic rolling terrain, times the host's build and one threshold search at the game's arguments.
static int Bench(uint32_t count) {
    uint32_t k, n;
    topt::size_for(count - 1, k, n);
    if (!topt::shape_ok(k, n, count)) return 6;
    std::vector<uint16_t> hm((size_t)count * count);
    uint32_t seed = 1126;
    for (uint32_t z = 0; z < count; z++)
        for (uint32_t x = 0; x < count; x++) { seed = seed * 1103515245u + 12345u; hm[(size_t)z * count + x] = (uint16_t)(20000 + ((x * 7 + z * 3) % 997) + ((seed >> 16) % 64)); }
    std::vector<uint32_t> slots((size_t)n * n);
    auto t0 = std::chrono::steady_clock::now();
    topt::build(slots.data(), k, n, hm.data(), count * 2, count, true);
    auto t1 = std::chrono::steady_clock::now();
    topt::Fields f{};
    topt::threshold(slots.data(), n, 15000 * (n / 256) * (n / 256) / 4, 256, 15000, f);
    auto t2 = std::chrono::steady_clock::now();
    printf("bench N %u: build %lld ms, threshold %u (splits %u) %lld ms\n", n, (long long)std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count(),
           f.thr, f.splits, (long long)std::chrono::duration_cast<std::chrono::milliseconds>(t2 - t1).count());
    return 0;
}
int main(int argc, char** argv) {
    if (argc == 3 && !strcmp(argv[1], "--bench")) return Bench((uint32_t)atoi(argv[2]));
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
