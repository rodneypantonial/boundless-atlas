"""Exactness oracle for the paint pager (native/atlas/paintpager.cpp, docs/044 TP-6).

Runs EA's own paint readers (P1 rect copy 0xC22360, P2 presence 0xC23800, P3 triangle test 0xC22EF0, P4 point
read 0xC21FF0) from a local game copy of Steam 1.67 TS3W.exe in Unicorn, twice per call on a synthetic map:
  - resident: every block in memory (all-zero blocks too), as EA keeps them; every block byte EA reads is recorded;
  - paged: the table state the pager leaves for that call (paint.exe case mode: our loader commit, cache, eviction,
    overflow and footprint code), absent blocks on an unmapped sentinel, so a read outside the footprint faults.
Pass: no fault on the paged run, equal outputs (P1 bytes, P2 layer list, P3 / P4 result and value), and every
block byte the resident run read lies in a tile the pager filled. For P3 it also measures, by brute force over
random triangles, how far outside the triangle's bounding box EA reads (the pager widens by 2 m). Nothing from the
game is written to disk or printed beyond counts.

usage: python paint_oracle.py <TS3W.exe 1.67> <paint.exe> [--quick]
"""
import os, random, struct, subprocess, sys, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from oracle import Ea  # noqa: E402  (PE sections of the game copy)
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, UC_HOOK_MEM_READ, UcError  # noqa: E402
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_ECX, UC_X86_REG_EAX  # noqa: E402

P1, P2, P3, P4, HEAP_FREE, PUSH_BACK = 0xC22360, 0xC23800, 0xC22EF0, 0xC21FF0, 0x4E5920, 0x934800
EXPECT = {P1: "8b4424148b542410", P2: "8b4424088b542404", P3: "558bec83e4f0", P4: "8b411c0fb654240c"}
OBJ, VEC, LAYERS, TABLES, BLOCKS = 0x20000000, 0x20001000, 0x20002000, 0x20100000, 0x30000000
SENT = 0x50000000  # never mapped
DST, OUTV, OUTB, TRI, RECT, OUTF = 0x40000000, 0x40800000, 0x40801000, 0x40900000, 0x40900100, 0x40900200
STACK, RET = 0x7F000000, 0x7E000000
W = H = 512
NL, SLOTS = 3, 48
TW, TH = ((W - 1) >> 4) + 1, ((H - 1) >> 4) + 1
NT = TW * TH


class Fault(Exception):
    pass


def new_uc(ea, nblocks):
    uc = Uc(UC_ARCH_X86, UC_MODE_32)
    for va, size, data in ea.secs:
        lo, hi = va & ~0xFFF, (va + size + 0xFFF) & ~0xFFF
        uc.mem_map(lo, hi - lo)
        uc.mem_write(va, data)
    for a, n in ((OBJ, 0x1000), (VEC, 0x1000), (LAYERS, 0x1000), (TABLES, 0x100000), (BLOCKS, (nblocks * 256 + 0xFFFF) & ~0xFFFF),
                 (DST, 0x800000), (OUTV, 0x100000), (TRI, 0x1000), (RET, 0x1000), (STACK - 0x100000, 0x100000)):
        uc.mem_map(a, n)
    obj = struct.pack("<9I", 0, 0, W, H, TW, TH, NT, VEC, VEC + 4 * NL) + bytes(0x100)
    uc.mem_write(OBJ, obj)
    uc.mem_write(VEC, b"".join(struct.pack("<I", LAYERS + 16 * i) for i in range(NL)))
    for i in range(NL):
        uc.mem_write(LAYERS + 16 * i, struct.pack("<II", TABLES + i * NT * 4, NT))
    uc.hook_add(UC_HOOK_CODE, _heap_free, begin=HEAP_FREE, end=HEAP_FREE)
    uc.hook_add(UC_HOOK_CODE, _push_back, begin=PUSH_BACK, end=PUSH_BACK)
    return uc


def _heap_free(uc, addr, size, _):  # EA's delete (thiscall, 1 arg): P2's drop of an all-zero block; no heap here
    esp = uc.reg_read(UC_X86_REG_ESP)
    ret = struct.unpack("<I", uc.mem_read(esp, 4))[0]
    uc.reg_write(UC_X86_REG_ESP, esp + 8)
    uc.reg_write(UC_X86_REG_EIP, ret)


def _push_back(uc, addr, size, _):
    raise Fault("P2 output vector grew past its capacity (push_back)")


def call(uc, fn, args):
    esp = STACK - 0x400 - 4 * len(args) - 4
    uc.mem_write(esp, struct.pack("<I", RET) + b"".join(struct.pack("<I", a & 0xFFFFFFFF) for a in args))
    uc.reg_write(UC_X86_REG_ESP, esp)
    uc.reg_write(UC_X86_REG_ECX, OBJ)
    uc.emu_start(fn, RET, count=20_000_000)
    return uc.reg_read(UC_X86_REG_EAX)


def synth(rng):
    src, blocks = [], []
    for _ in range(NL * NT):
        r = rng.randrange(10)
        if r < 3:
            src.append(rng.randrange(256))
            continue
        if r == 3:
            b = bytes(256)
        elif r == 4:
            b = bytes([rng.randrange(1, 256)]) * 256
        else:
            b = bytes(rng.randrange(256) if rng.randrange(3) else 0 for _ in range(256))
        src.append(0x100 + len(blocks))
        blocks.append(b)
    return src, blocks


def make_calls(rng, n):
    calls = []
    for i in range(n):
        kind = 1 + i % 4
        x0, z0 = rng.randrange(W), rng.randrange(H)
        rect = [x0, z0, min(W, x0 + 1 + rng.randrange(96)), min(H, z0 + 1 + rng.randrange(96))]
        if rng.random() < 0.05:
            rect = [0, 0, W, H]  # larger than the cache: overflow
        tri = [0.0] * 12
        if kind == 3:
            cx, cz, s = rng.uniform(0, W), rng.uniform(0, H), rng.choice((0.3, 4, 20, 90))
            for v in range(3):
                tri[4 * v] = min(W - 0.01, max(0.0, cx + rng.uniform(-s, s)))
                tri[4 * v + 2] = min(H - 0.01, max(0.0, cz + rng.uniform(-s, s)))
            if rng.random() < 0.5:
                rect = [0, 0, W, H]
        x, z = rng.randrange(W + 8), rng.randrange(H + 8)
        layer = rng.randrange(NL)
        calls.append((kind, layer, x, z, rect, tri, rng.randrange(256), rng.randrange(2)))
    return calls


def run(uc, c, table_words, touched=None):
    kind, layer, x, z, rect, tri, a3, a4 = c
    uc.mem_write(TABLES, struct.pack(f"<{len(table_words)}I", *table_words))
    hook = None
    if touched is not None:
        def rd(u, access, addr, size, value, _):
            for a in range(addr, addr + size):
                touched.add(a - BLOCKS)
        hook = uc.hook_add(UC_HOOK_MEM_READ, rd, begin=BLOCKS, end=BLOCKS + 0x0FFFFFFF)
    try:
        if kind == 1:
            rw, rh = rect[2] - rect[0], rect[3] - rect[1]
            uc.mem_write(DST, b"\xCD" * (rw * rh))
            uc.mem_write(RECT, struct.pack("<4i", *rect))
            call(uc, P1, [layer, RECT, DST, rw, 1])
            return bytes(uc.mem_read(DST, rw * rh))
        if kind == 2:
            uc.mem_write(RECT, struct.pack("<4i", *rect))
            uc.mem_write(OUTV, struct.pack("<III", OUTB, OUTB, OUTB + 0x1000))
            call(uc, P2, [RECT, OUTV])
            b, e = struct.unpack("<II", uc.mem_read(OUTV, 8))
            return bytes(uc.mem_read(b, e - b))
        if kind == 3:
            uc.mem_write(TRI, struct.pack("<12f", *tri))
            uc.mem_write(RECT, struct.pack("<4i", *rect))
            return call(uc, P3, [layer, TRI, a3, a4, RECT]) & 0xFF
        uc.mem_write(OUTF, struct.pack("<f", -1.0))
        r = call(uc, P4, [x, z, layer, OUTF]) & 0xFF
        return (r, bytes(uc.mem_read(OUTF, 4)))
    finally:
        if hook is not None:
            uc.hook_del(hook)


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    exe, driver = sys.argv[1], sys.argv[2]
    quick = "--quick" in sys.argv
    ea = Ea(exe)
    for a, want in EXPECT.items():
        for va, size, data in ea.secs:
            if va <= a < va + size and data[a - va:a - va + len(want) // 2] != bytes.fromhex(want):
                sys.exit(f"wrong game copy: bytes at {a:#x} differ (need Steam 1.67 TS3W.exe)")
    rng = random.Random(1127)
    src, blocks = synth(rng)
    calls = make_calls(rng, 200 if quick else 800)
    tmp = tempfile.mkdtemp(prefix="paint-")
    inp, out = os.path.join(tmp, "case.bin"), os.path.join(tmp, "state.bin")
    with open(inp, "wb") as f:
        f.write(struct.pack("<7I", 0x31545050, W, H, NL, SLOTS, len(blocks), len(calls)))
        f.write(struct.pack(f"<{len(src)}I", *src))
        f.write(b"".join(blocks))
        for kind, layer, x, z, rect, tri, a3, a4 in calls:
            f.write(struct.pack("<4I4i12f", kind, layer, x, z, *rect, *tri))
    r = subprocess.run([driver, inp, out], capture_output=True, text=True)
    print(r.stdout.strip())
    if r.returncode != 0:
        sys.exit(f"paint.exe case mode failed: rc={r.returncode} {r.stderr.strip()}")
    state = open(out, "rb").read()
    assert len(state) == len(calls) * NL * NT, "state size"

    resident_words = [BLOCKS + 256 * (s - 0x100) if s >= 0x100 else s for s in src]
    zero = [s >= 0x100 and blocks[s - 0x100] == bytes(256) for s in src]
    owner = {src[k] - 0x100: k for k in range(NL * NT) if src[k] >= 0x100}  # block -> table slot
    uv, up = new_uc(ea, len(blocks)), new_uc(ea, len(blocks))
    fails, widen, tri_reads = 0, 0, 0
    for ci, c in enumerate(calls):
        st = state[ci * NL * NT:(ci + 1) * NL * NT]
        # the pager's table: 0 sentinel, 1 resident block (the driver checked its bytes), 2 entry <= 0xFF
        paged_words = [SENT if st[k] == 0 else resident_words[k] if st[k] == 1 else (0 if zero[k] else src[k]) for k in range(NL * NT)]
        touched = set()
        tag = f"call {ci} kind P{c[0]} layer {c[1]} rect {c[4]}"
        try:
            want = run(uv, c, resident_words, touched)
        except (UcError, Fault) as e:
            fails += 1
            print(f"FAIL resident run: {e} {tag}")
            continue
        try:
            got = run(up, c, paged_words)
        except (UcError, Fault) as e:
            fails += 1
            print(f"FAIL paged run faulted (read outside the filled footprint?): {e} {tag}")
            continue
        if got != want:
            fails += 1
            print(f"FAIL outputs differ {tag}")
            continue
        outside = [o for o in touched if st[owner[o // 256]] != 1 and not zero[owner[o // 256]]]  # all-zero blocks are entry 0 when paged
        if outside:
            fails += 1
            print(f"FAIL {len(outside)} block bytes read outside the filled tiles {tag}")
            continue
        if c[0] == 3:  # brute force: how far outside the triangle's box EA read, in metres
            tri = c[5]
            xs, zs = [tri[0], tri[4], tri[8]], [tri[2], tri[6], tri[10]]
            for o in touched:
                k = owner[o // 256]
                t = k % NT
                mx, mz = (t % TW) * 16 + (o % 256) % 16, (t // TW) * 16 + (o % 256) // 16
                d = max(min(xs) - mx - 1, mx - max(xs), min(zs) - mz - 1, mz - max(zs), 0)
                widen = max(widen, d)
                tri_reads += 1
    print(f"paint oracle: {len(calls) - fails}/{len(calls)} calls equal on paged and resident maps; "
          f"P3: {tri_reads} block bytes read, at most {widen:.2f} m outside the triangle's box (pager widens by 2 m)")
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
