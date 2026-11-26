"""Exactness oracle for the height pager (native/atlas/heightpager.cpp, docs/044 TP-5).

Runs EA's own height readers from a local game copy of Steam 1.67 TS3W.exe in Unicorn on a synthetic map:
  - sampler 0xC29C60 (vtable slot 0x1076934) on a 257 x 257 height-field shape over the array, against our sampler on
    the paged map (heights.exe sample mode: our loader, section, bands and shape table): equal outputs;
  - footprints: every height byte EA reads is recorded and must lie in the rows the pager maps for that site:
      H2 bilinear 0xC29EE0: rows ebx, ebx + 1 (ebx read at the getter call 0xC29F69) +- 4;
      H5 accessors 0xAA83D0 (row z) and 0xAA8410 (row int(z / spacing)), each with the next row, +- 4;
      H4 inner readers 0xC320C0 (light map), 0xC32250 (normal map), 0xC32480 (packed normals): rect rows +- 4.
    H3 0xC24380 reads rows z0 .. z0 + h of the cell rect (read in the disassembly, docs/044 §9.7), not run here.
Nothing from the game is written to disk or printed beyond counts.

usage: python heights_oracle.py <TS3W.exe 1.67> <heights.exe> [--quick]
"""
import os, random, struct, subprocess, sys, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from oracle import Ea  # noqa: E402  (PE sections of the game copy)
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, UC_HOOK_MEM_READ, UcError  # noqa: E402
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_ECX, UC_X86_REG_EBX  # noqa: E402

SAMPLE, BILIN, ACC1, ACC4, LIGHT, NORMAL, PACKED = 0xC29C60, 0xC29EE0, 0xAA83D0, 0xAA8410, 0xC320C0, 0xC32250, 0xC32480
EXPECT = {SAMPLE: "558bec83e4f0", BILIN: "5155", ACC1: "8b4114568b742408", ACC4: "f30f1005", LIGHT: "8b442418", NORMAL: "558bec83e4f0", PACKED: "558bec83e4f0"}
W = H = 513
STRIDE = W * 2
ARR = 0x30000000                # the samples
OBJ, MAP, SHAPE, OUT, VEC = 0x20000000, 0x20001000, 0x20002000, 0x20003000, 0x20004000
DST = 0x40000000
STACK, RET = 0x7F000000, 0x7E000000
FLOOR = RET + 0x100
PAD = 4


def xorshift(seed):
    s = seed
    while True:
        s ^= (s << 13) & 0xFFFFFFFF
        s ^= s >> 17
        s ^= (s << 5) & 0xFFFFFFFF
        yield s


def make_map(seed):
    g = xorshift(seed)
    return [next(g) & 0xFFFF for _ in range(W * H)]


def new_uc(ea, arr):
    uc = Uc(UC_ARCH_X86, UC_MODE_32)
    for va, size, data in ea.secs:
        lo, hi = va & ~0xFFF, (va + size + 0xFFF) & ~0xFFF
        uc.mem_map(lo, hi - lo)
        uc.mem_write(va, data)
    for a, n in ((OBJ, 0x10000), (ARR - 0x10000, (W * H * 2 + 0x2FFFF) & ~0xFFFF), (DST, 0x1000000), (RET, 0x1000), (STACK - 0x100000, 0x100000)):
        uc.mem_map(a, n)
    uc.mem_write(ARR, struct.pack("<%dH" % len(arr), *arr))
    # the CRT floor 0xF7EDF0 reads the TIB (not set up here): our floor, x87 round-down of the double argument
    code = bytes.fromhex("83ec04" "d93c24" "668b0424" "660d0004" "6625fff7" "6689442402" "d96c2402" "dd442408" "d9fc" "d92c24" "83c404" "c3")
    uc.mem_write(FLOOR, code)
    rel = FLOOR - (0xF7EDF0 + 5)
    uc.mem_write(0xF7EDF0, bytes([0xE9]) + struct.pack("<i", rel))
    return uc


def call(uc, fn, args, ecx=0):
    esp = STACK - 0x200 - 4 * len(args) - 4
    uc.mem_write(esp, struct.pack("<I", RET) + b"".join(struct.pack("<I", a & 0xFFFFFFFF) for a in args))
    uc.reg_write(UC_X86_REG_ESP, esp)
    uc.reg_write(UC_X86_REG_ECX, ecx)
    uc.emu_start(fn, RET)


class Reads:
    """Rows of the array that EA's code read during one call."""

    def __init__(self, uc):
        self.rows = set()
        uc.hook_add(UC_HOOK_MEM_READ, self._hook, begin=ARR - 0x10000, end=ARR + W * H * 2 + 0x10000)

    def _hook(self, uc, access, addr, size, value, _):
        for a in (addr, addr + size - 1):
            self.rows.add((a - ARR) // STRIDE if a >= ARR else -1 - (ARR - a - 1) // STRIDE)


def f32(x):
    return struct.unpack("<I", struct.pack("<f", x))[0]


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    ea = Ea(sys.argv[1])
    for a, want in EXPECT.items():
        for va, size, data in ea.secs:
            if va <= a < va + size and data[a - va:a - va + len(want) // 2].hex() != want:
                sys.exit(f"wrong game copy: bytes at {a:#x} differ (need Steam 1.67 TS3W.exe)")
    quick = "--quick" in sys.argv
    n = 200 if quick else 1000
    arr = make_map(7)
    rng = random.Random(44)
    fails = []

    # 1. sampler: EA on the flat array vs ours on the paged map
    cases = []
    for _ in range(n):
        x0, z0 = rng.choice((0, 256)), rng.choice((0, 256))
        x, z = rng.choice((rng.randint(-30, 290), rng.choice((-2**31, 2**31 - 1, -1, 0, 256, 257)))), rng.randint(-30, 290)
        cases.append((x0, z0, x, z))
    with tempfile.TemporaryDirectory() as td:
        fi, fo = os.path.join(td, "in.txt"), os.path.join(td, "out.txt")
        with open(fi, "w") as f:
            f.writelines(f"{a} {b} {c} {d}\n" for a, b, c, d in cases)
        subprocess.run([sys.argv[2], "sample", fi, fo], check=True)
        ours = [float(v) for v in open(fo).read().split()]
    uc = new_uc(ea, arr)
    same = 0
    for (x0, z0, x, z), got in zip(cases, ours):
        uc.mem_write(SHAPE + 0x90, struct.pack("<IIII", ARR + z0 * STRIDE + x0 * 2, STRIDE, 257, 257))
        call(uc, SAMPLE, [OUT, x, z], SHAPE)
        v = struct.unpack("<4f", uc.mem_read(OUT, 16))
        same += v[0] == got and len(set(v)) == 1
    if same != len(cases):
        fails.append(f"sampler: {len(cases) - same} of {len(cases)} differ")

    # 2. footprints
    worst = {}

    def footprint(name, lo, hi, rows):
        if not rows:
            return
        out = [r for r in rows if r < lo - PAD or r > hi + PAD]
        worst[name] = max(worst.get(name, 0), max(max(lo - r, r - hi, 0) for r in rows))
        if out:
            fails.append(f"{name}: read rows {min(out)}..{max(out)} outside {lo}..{hi} +- {PAD}")

    # H2 bilinear: holder +0x24 / +0x28 scale, +0x2C 1 / spacing, +0x3C / +0x40 size in samples, +0x08 map; map +0x14 w, +0x38 samples
    uc = new_uc(ea, arr)
    uc.mem_write(MAP, bytes(0x64))
    uc.mem_write(MAP + 0x14, struct.pack("<II", W, H))
    uc.mem_write(MAP + 0x38, struct.pack("<I", ARR))
    uc.mem_write(OBJ, bytes(0x60))
    uc.mem_write(OBJ + 8, struct.pack("<I", MAP))
    uc.mem_write(OBJ + 0x24, struct.pack("<fff", 0.25, 1.0, 1.0))
    uc.mem_write(OBJ + 0x3C, struct.pack("<II", W, H))
    seen = {}
    uc.hook_add(UC_HOOK_CODE, lambda u, a, s, _: seen.__setitem__("ebx", u.reg_read(UC_X86_REG_EBX)), begin=0xC29F69, end=0xC29F69)
    rd = Reads(uc)
    for _ in range(n):
        x, z = rng.uniform(-3, W + 3), rng.uniform(-3, H + 3)
        rd.rows.clear()
        seen.clear()
        call(uc, BILIN, [f32(x), f32(z), 0], OBJ)
        if "ebx" in seen:
            footprint("H2 0xC29EE0", seen["ebx"], seen["ebx"] + 1, rd.rows)
        elif rd.rows:
            fails.append("H2: read without the getter")
    # H5 accessors on the map object (+0x08 height scale, +0x0C spacing)
    uc = new_uc(ea, arr)
    uc.mem_write(MAP, bytes(0x64))
    uc.mem_write(MAP + 8, struct.pack("<ff", 0.25, 1.0))
    uc.mem_write(MAP + 0x14, struct.pack("<II", W, H))
    uc.mem_write(MAP + 0x38, struct.pack("<I", ARR))
    rd = Reads(uc)
    for _ in range(n):
        x, z = rng.randint(0, W + 2), rng.randint(0, H + 2)
        rd.rows.clear()
        call(uc, ACC1, [x, z], MAP)
        footprint("H5 0xAA83D0", z, z + 1, rd.rows)
        fx, fz = rng.uniform(-2, W + 2), rng.uniform(-2, H + 2)
        rd.rows.clear()
        call(uc, ACC4, [f32(fx), f32(fz)], MAP)
        t = struct.unpack("<f", struct.pack("<f", fz))[0]
        footprint("H5 0xAA8410", int(t), int(t) + 1, rd.rows)
    # H4 inner readers: (dst, dst pitch, src, stride, w, h[, vec])
    uc = new_uc(ea, arr)
    uc.mem_write(VEC, struct.pack("<4f", 1.0, 1.0, 1.0, 1.0))
    rd = Reads(uc)
    for _ in range(n // 4):
        z0, x0 = rng.randint(0, H - 2), rng.randint(0, W - 2)
        h, w = rng.randint(1, min(257, H - z0)), rng.randint(1, min(257, W - x0))
        src = ARR + z0 * STRIDE + x0 * 2
        for name, fn, args in (("H4 0xC320C0", LIGHT, [DST, w * 4, src, STRIDE, w, h]),
                               ("H4 0xC32250", NORMAL, [DST, w * 4, src, STRIDE, w, h, VEC]),
                               ("H4 0xC32480", PACKED, [DST, w * 4, src, STRIDE, w, h, VEC])):
            rd.rows.clear()
            try:
                call(uc, fn, args)
            except UcError as e:
                fails.append(f"{name}: emulation stopped ({e}) at z0 {z0} h {h}")
                continue
            footprint(name, z0, z0 + h, rd.rows)
    print("height oracle: sampler %d/%d equal; footprints, rows outside the site's rows (worst): %s%s"
          % (same, len(cases), ", ".join(f"{k} {v}" for k, v in sorted(worst.items())), "" if not fails else ""))
    for f in fails[:10]:
        print("FAIL", f)
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
