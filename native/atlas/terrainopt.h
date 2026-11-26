// Terrain optimizer copy, our own implementation (docs/044 TP-1). Builds the N x N grid of 4-byte slots
// (low word height, high word error) and answers the triangle-budget threshold search over a flat array, so
// the 64-bit host can own the copy that EA builds in one 268.5 MB block at 8192 m. Header-only, no Windows,
// built into atlas-oop.dll (x64) and the offline tests (x86 / x64). Exactness against EA's own code is
// checked by tools/selftest/terrainopt (emulator oracle on synthetic height maps), never assumed.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace topt {

// Fields of EA's optimizer object that the threshold search leaves behind (offsets in docs/044 §1.1).
struct Fields {
    uint16_t thr;      // +0x04
    uint32_t levels;   // +0x10
    uint32_t tris;     // +0x18
    uint32_t splits;   // +0x1C
    uint32_t cs;       // +0x20 chunk size in vertices
    uint32_t chunk;    // +0x24
    uint32_t x0, z0;   // +0x28, +0x2C
};

// N = 2^k + 1, the smallest that is >= arg (arg = samples per side - 1, as the game passes it).
inline void size_for(uint32_t arg, uint32_t& k, uint32_t& n) {
    k = 0;
    if (arg > 2) { do { ++k; } while ((1u << k) + 1 < arg); }
    n = (1u << k) + 1;
}

// Shape check: the cases this implementation reproduces (real worlds are far inside them). Outside, the
// caller stands down to EA's own path.
inline bool shape_ok(uint32_t k, uint32_t n, uint32_t count) { return k >= 2 && k <= 14 && count >= 1 && count <= n; }

inline uint16_t mid_err(uint32_t h, uint32_t a, uint32_t b) {
    int32_t s = (int32_t)(a + b);
    int32_t v = (int32_t)h - (s >> 1) - (s & 1);
    return (uint16_t)(v < 0 ? -v : v);
}

struct Grid {
    uint32_t* s;  // N x N slots, row-major
    uint32_t n;
    uint16_t h(uint32_t z, uint32_t x) const { return (uint16_t)s[(size_t)z * n + x]; }
    uint16_t e(uint32_t z, uint32_t x) const { return (uint16_t)(s[(size_t)z * n + x] >> 16); }
    void set_e(uint32_t z, uint32_t x, uint16_t v) { uint32_t& c = s[(size_t)z * n + x]; c = (c & 0xFFFFu) | ((uint32_t)v << 16); }
    void max_e(uint32_t z, uint32_t x, uint16_t v) { if (e(z, x) < v) set_e(z, x, v); }
};

// Copy `count` x `count` samples (row stride in bytes) into the low words, pad each row to N with its last
// sample and the rows past `count` with row count-1, then the error pass. `flag` is the game's byte that turns
// on the level propagation. Slots must hold N x N entries; high words are fully written.
inline void build(uint32_t* slots, uint32_t k, uint32_t n, const uint16_t* src, uint32_t stride_bytes, uint32_t count, bool flag) {
    Grid g{slots, n};
    const uint8_t* row = (const uint8_t*)src;
    for (uint32_t z = 0; z < count; ++z, row += stride_bytes) {
        const uint16_t* r = (const uint16_t*)row;
        uint32_t* d = slots + (size_t)z * n;
        for (uint32_t x = 0; x < count; ++x) d[x] = r[x];
        for (uint32_t x = count; x < n; ++x) d[x] = r[count - 1];
    }
    for (uint32_t z = count; z < n; ++z)
        for (uint32_t x = 0; x < n; ++x) slots[(size_t)z * n + x] = slots[(size_t)(count - 1) * n + x] & 0xFFFFu;
    for (size_t i = 0; i < (size_t)n * n; ++i) slots[i] &= 0xFFFFu;

    const uint32_t m = n - 1;  // 2^k
    // Level 0 edge midpoints: vertical on odd rows (even x), horizontal on even rows (odd x).
    for (uint32_t z = 0; z <= m; ++z) {
        if (z & 1) { for (uint32_t x = 0; x <= m; x += 2) g.set_e(z, x, mid_err(g.h(z, x), g.h(z - 1, x), g.h(z + 1, x))); }
        else { for (uint32_t x = 0; x < m; x += 2) g.set_e(z, x + 1, mid_err(g.h(z, x + 1), g.h(z, x), g.h(z, x + 2))); }
    }
    if (!flag) return;
    for (uint32_t l = 0; l < k; ++l) {
        const uint32_t s = 1u << l, d = 2u << l;
        if (l > 0) {
            const uint32_t hh = s >> 1;
            bool odd = false;
            for (uint32_t z = 0; z <= m; z += s, odd = !odd) {
                const uint32_t zb = z > 0 ? z - hh : z + hh, zc = z < m ? z + hh : z - hh;
                if (!odd) {  // horizontal edges of level l at (z, x + s)
                    for (uint32_t x = 0; x < m; x += d) {
                        const uint32_t c = x + s;
                        g.set_e(z, c, mid_err(g.h(z, c), g.h(z, x), g.h(z, x + d)));
                        g.max_e(z, c, g.e(zb, c - hh)); g.max_e(z, c, g.e(zb, c + hh));
                        g.max_e(z, c, g.e(zc, c - hh)); g.max_e(z, c, g.e(zc, c + hh));
                    }
                } else {  // vertical edges of level l at (z, x), x = 0, d, ..., m
                    const uint32_t za = z - s, zd = z + s;
                    for (uint32_t x = 0; x <= m; x += d) {
                        g.set_e(z, x, mid_err(g.h(z, x), g.h(za, x), g.h(zd, x)));
                        if (x > 0) { g.max_e(z, x, g.e(zb, x - hh)); g.max_e(z, x, g.e(zc, x - hh)); }
                        if (x < m) { g.max_e(z, x, g.e(zb, x + hh)); g.max_e(z, x, g.e(zc, x + hh)); }
                    }
                }
            }
        }
        // Centres of level l: diagonal midpoint, the diagonal alternating per row and per column.
        bool odd = false;
        for (uint32_t z = s; z <= m; z += d, odd = !odd) {
            int32_t ev = odd ? -(int32_t)s : (int32_t)s;
            for (uint32_t x = s; x < m; x += d, ev = -ev) {
                g.set_e(z, x, mid_err(g.h(z, x), g.h(z + s, (uint32_t)((int32_t)x + ev)), g.h(z - s, (uint32_t)((int32_t)x - ev))));
                g.max_e(z, x, g.e(z - s, x)); g.max_e(z, x, g.e(z + s, x));
                g.max_e(z, x, g.e(z, x - s)); g.max_e(z, x, g.e(z, x + s));
            }
        }
    }
}

// Triangle recursion over one chunk, counting only (the game's own code builds the index lists).
struct Walker {
    const uint32_t* s;
    uint32_t levels2, splits, tris;
    uint16_t thr;
    void walk(uint32_t apex, uint32_t left, uint32_t right, uint32_t level) {
        for (;;) {
            const uint32_t mid = (left + right) >> 1;
            if (level == 0) break;
            if (level < levels2 && (uint16_t)(s[mid] >> 16) <= thr) break;
            ++splits;
            walk(mid, right, apex, level - 1);
            const uint32_t a = apex;
            apex = mid; right = left; left = a; --level;
        }
        ++tris;
    }
};

inline uint32_t levels_for(uint32_t cs) {
    uint32_t l = 0;
    if (cs > 1) { do { ++l; } while ((1u << l) < cs); }
    return l;
}

// One chunk: corners from the chunk number, four recursions from the centre.
inline void chunk(const uint32_t* slots, uint32_t n, Fields& f, Walker& w) {
    const uint32_t cs = f.cs, cpr = n / cs;
    const uint32_t cz = f.chunk / cpr, cx = f.chunk % cpr;
    const uint32_t x0 = cs * cx, z0 = cs * cz;
    const uint32_t bl = (z0 + cs) * n + x0, br = bl + cs, tl = n * z0 + x0, tr = tl + cs;
    const uint32_t c = (cs / 2 + z0) * n + cs / 2 + x0, lv = 2 * f.levels - 1;
    f.x0 = x0; f.z0 = z0;
    w.s = slots; w.levels2 = 2 * f.levels; w.thr = f.thr; w.splits = 4; w.tris = 0;
    w.walk(c, bl, tl, lv);
    w.walk(c, br, bl, lv);
    w.walk(c, tr, br, lv);
    w.walk(c, tl, tr, lv);
    f.tris = w.tris; f.splits = w.splits;
}

// Every chunk at the current threshold; stops at the first chunk past `cap`.
inline void all_chunks(const uint32_t* slots, uint32_t n, Fields& f, uint32_t cap) {
    const uint32_t cpr = n / f.cs, total = cpr * cpr;
    uint32_t tris = 0, splits = 0;
    Walker w{};
    for (uint32_t i = 0; i < total; ++i) {
        f.chunk = i;
        chunk(slots, n, f, w);
        tris += f.tris; splits += f.splits;
        if (f.splits > cap) { f.tris = f.splits = 0x1000000u; return; }
    }
    f.tris = tris; f.splits = splits;
}

// Binary search for the error threshold whose split count fits `budget` (at most 16 rounds).
inline uint16_t threshold(const uint32_t* slots, uint32_t n, uint32_t budget, uint32_t cs, uint32_t cap, Fields& f) {
    f.cs = cs;
    f.levels = levels_for(cs);
    uint32_t lo = 0, hi = 0xFFFF;
    for (int i = 0; i < 16; ++i) {
        const uint16_t t = (uint16_t)((lo + hi) >> 1);
        f.thr = t;
        all_chunks(slots, n, f, cap);
        if (f.splits > budget) { if (lo == t) break; lo = t; }
        else { if (hi == t) break; hi = t; }
    }
    return f.thr;
}

}  // namespace topt
