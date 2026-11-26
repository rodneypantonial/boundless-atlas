"""Exactness oracle for native/atlas/terrainopt.h (docs/044 TP-1).

Runs EA's own optimizer code (copy 0xC88330 with its error pass 0xC87C60, threshold search 0xC88B30) from a
local game copy of Steam 1.67 TS3W.exe in the Unicorn x86 emulator on synthetic height maps, runs our
implementation through driver.exe on the same input, and compares every slot and every field. Nothing from the
game is written to disk or printed beyond counts.

Python, not TypeScript: Unicorn has no maintained Node binding. Needs `pip install unicorn` (2.x).

usage: python oracle.py <TS3W.exe 1.67> <driver.exe> [--quick]
"""
import os, random, struct, subprocess, sys, tempfile

from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, UcError
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_ECX, UC_X86_REG_EAX

COPY, THRESH, MEMCPY, FLAG = 0xC88330, 0xC88B30, 0xF7E8A6, 0x118454C
OBJ, ROWS, BLOCK, SRC, STACK, RET = 0x20000000, 0x20100000, 0x21000000, 0x40000000, 0x7F000000, 0x7E000000
EXPECT_BYTES = {COPY: bytes.fromhex("8B54240C535556"), THRESH: bytes.fromhex("8B442408"), FLAG: None}


def size_for(arg):
    k = 0
    if arg > 2:
        k = 1
        while (1 << k) + 1 < arg:
            k += 1
    return k, (1 << k) + 1


class Ea:
    def __init__(self, exe):
        b = open(exe, "rb").read()
        pe = struct.unpack_from("<I", b, 0x3C)[0]
        ns, osz = struct.unpack_from("<H", b, pe + 6)[0], struct.unpack_from("<H", b, pe + 20)[0]
        self.base = struct.unpack_from("<I", b, pe + 24 + 28)[0]
        self.secs = []
        so = pe + 24 + osz
        for i in range(ns):
            _, vs, va, rs, ro = struct.unpack_from("<8sIIII", b, so + i * 40)
            self.secs.append((self.base + va, max(vs, rs), b[ro:ro + rs]))
        self.b = b

    def check(self):
        for a, want in EXPECT_BYTES.items():
            if want is None:
                continue
            for va, size, data in self.secs:
                if va <= a < va + size:
                    got = data[a - va:a - va + len(want)]
                    if got != want:
                        sys.exit(f"wrong game copy: bytes at {a:#x} differ (need Steam 1.67 TS3W.exe)")

    def new_uc(self, n):
        uc = Uc(UC_ARCH_X86, UC_MODE_32)
        for va, size, data in self.secs:
            lo, hi = va & ~0xFFF, (va + size + 0xFFF) & ~0xFFF
            uc.mem_map(lo, hi - lo)
            uc.mem_write(va, data)
        uc.mem_map(OBJ, 0x1000)
        uc.mem_map(ROWS, 0x100000)
        uc.mem_map(BLOCK, (n * n * 4 + 0xFFFF) & ~0xFFFF)
        uc.mem_map(SRC, 0x01000000)
        uc.mem_map(STACK - 0x100000, 0x100000)
        uc.hook_add(UC_HOOK_CODE, self._memcpy, begin=MEMCPY, end=MEMCPY)
        return uc

    @staticmethod
    def _memcpy(uc, addr, size, _):
        esp = uc.reg_read(UC_X86_REG_ESP)
        ret, dst, src, ln = struct.unpack("<IIII", uc.mem_read(esp, 16))
        uc.mem_write(dst, bytes(uc.mem_read(src, ln)))
        uc.reg_write(UC_X86_REG_EAX, dst)
        uc.reg_write(UC_X86_REG_ESP, esp + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def call(self, uc, fn, args):
        esp = STACK - 0x100 - 4 * len(args) - 4
        uc.mem_write(esp, struct.pack("<I", RET) + b"".join(struct.pack("<I", a) for a in args))
        uc.reg_write(UC_X86_REG_ESP, esp)
        uc.reg_write(UC_X86_REG_ECX, OBJ)
        uc.emu_start(fn, RET)

    def run(self, k, n, count, stride, flag, budget, cs, cap, src):
        uc = self.new_uc(n)
        uc.mem_write(FLAG, bytes([flag]))
        uc.mem_write(BLOCK, b"\xEF\xBE\xAD\xDE" * (n * n))
        uc.mem_write(ROWS, b"".join(struct.pack("<I", BLOCK + i * n * 4) for i in range(n)))
        obj = struct.pack("<IIIIIIIIIIIII", ROWS, 0, n, k, 0, 0, 0, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0)
        uc.mem_write(OBJ, obj)
        uc.mem_write(SRC, src)
        self.call(uc, COPY, [SRC, stride, count])
        self.call(uc, THRESH, [budget, cs, cap])
        slots = bytes(uc.mem_read(BLOCK, n * n * 4))
        o = struct.unpack("<13I", uc.mem_read(OBJ, 52))
        fields = (o[1] & 0xFFFF, o[4], o[6], o[7], o[8], o[9], o[10], o[11])
        return slots, fields


def make_src(rng, count, stride, kind):
    rows = []
    for z in range(count):
        if kind == "flat":
            r = [1000] * count
        elif kind == "ramp":
            r = [(x * 37 + z * 11) & 0xFFFF for x in range(count)]
        elif kind == "full":
            r = [rng.randrange(65536) for _ in range(count)]
        elif kind == "small":
            r = [30000 + rng.randrange(-40, 41) for _ in range(count)]
        elif kind == "ridge":
            r = [(60000 if x % 16 == 0 or z % 16 == 7 else 200) for x in range(count)]
        else:  # spikes on 64-sample seams and edges
            r = [(65535 if (x % 64 in (0, 63) or z % 64 in (0, 63)) and rng.random() < 0.3 else 1234) for x in range(count)]
        row = struct.pack(f"<{count}H", *r) + b"\x5A" * (stride - 2 * count)
        rows.append(row)
    return b"".join(rows)


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    exe, driver = sys.argv[1], sys.argv[2]
    quick = "--quick" in sys.argv
    ea = Ea(exe)
    ea.check()
    rng = random.Random(1126)
    counts = [5, 9, 17, 33, 65, 100, 129, 257] + ([] if quick else [513])
    kinds = ["flat", "ramp", "full", "small", "ridge", "seams"]
    cases = fails = 0
    tmp = tempfile.mkdtemp(prefix="topt-")
    for count in counts:
        k, n = size_for(count - 1)
        if k < 2:
            continue
        for kind in kinds:
            for flag in (0, 1):
                stride = count * 2 + rng.choice((0, 6))
                cs = min(256, 1 << max(2, k - rng.choice((0, 1, 2))))
                budget = rng.choice((10, 500, 20000, 1 << 30))
                cap = rng.choice((15000, 35000, 50))
                src = make_src(rng, count, stride, kind)
                want_slots, want_f = ea.run(k, n, count, stride, flag, budget, cs, cap, src)
                inp = os.path.join(tmp, "in.bin")
                out = os.path.join(tmp, "out.bin")
                with open(inp, "wb") as f:
                    f.write(struct.pack("<8I", k, n, count, stride, flag, budget, cs, cap) + src)
                r = subprocess.run([driver, inp, out], capture_output=True)
                cases += 1
                tag = f"count={count} n={n} kind={kind} flag={flag} cs={cs} budget={budget} cap={cap}"
                if r.returncode != 0:
                    fails += 1
                    print(f"FAIL driver rc={r.returncode} {tag}")
                    continue
                got = open(out, "rb").read()
                got_slots, got_f = got[:n * n * 4], struct.unpack("<8I", got[n * n * 4:])
                if got_slots != want_slots:
                    bad = [i for i in range(n * n) if got_slots[4 * i:4 * i + 4] != want_slots[4 * i:4 * i + 4]]
                    i = bad[0]
                    w, g = struct.unpack_from("<I", want_slots, 4 * i)[0], struct.unpack_from("<I", got_slots, 4 * i)[0]
                    fails += 1
                    print(f"FAIL slots {len(bad)} differ, first z={i // n} x={i % n} ea={w:#010x} ours={g:#010x} {tag}")
                elif tuple(got_f) != tuple(want_f):
                    fails += 1
                    print(f"FAIL fields ea={want_f} ours={tuple(got_f)} {tag}")
    print(f"terrainopt oracle: {cases - fails}/{cases} cases bit-identical")
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
