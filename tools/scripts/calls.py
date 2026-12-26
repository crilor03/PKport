"""Print an annotated outline of functions: calls, constants and returns.

Usage: python -I calls.py <elf> <survey.json> <hex address>...
"""
import bisect
import json
import struct
import sys

d = open(sys.argv[1], "rb").read()
_, OFF, BASE, _, SIZE, _, _, _ = struct.unpack_from("<8I", d, struct.unpack_from("<I", d, 28)[0])
F = json.load(open(sys.argv[2]))["functions"]
R = "zero at v0 v1 a0 a1 a2 a3 t0 t1 t2 t3 t4 t5 t6 t7 s0 s1 s2 s3 s4 s5 s6 s7 t8 t9 k0 k1 gp sp fp ra".split()


def w(a):
    return struct.unpack_from("<I", d, OFF + a - BASE)[0]


def text(a):
    if not BASE <= a < BASE + SIZE:
        return ""
    s = d[OFF + a - BASE:OFF + a - BASE + 48].split(b"\0")[0]
    return repr(s.decode()) if len(s) > 3 and all(32 <= c < 127 or c == 10 for c in s) else ""


for arg in sys.argv[3:]:
    f = int(arg, 16)
    i = bisect.bisect_right(F, f)
    end = F[i] if i < len(F) else f + 0x400
    print(f"\n== {f:#x} size {end - f:#x}")
    regs = {}
    for pc in range(f, end, 4):
        x = w(pc)
        op, rs, rt, im = x >> 26, (x >> 21) & 31, (x >> 16) & 31, x & 0xFFFF
        si = im - 0x10000 if im & 0x8000 else im
        if op == 15:
            regs[rt] = im << 16
        elif op in (9, 13) and (rs in regs or rs == 0):
            v = (regs.get(rs, 0) + (si if op == 9 else im)) & 0xFFFFFFFF
            regs[rt] = v
            if 4 <= rt <= 11 or v > 0xFFFF:
                print(f"  {pc:x} {R[rt]} = {v:#x} {text(v)}")
        elif op == 3:
            print(f"  {pc:x} CALL {(x & 0x3FFFFFF) << 2:#x}")
        elif op in (35, 43) and rs in regs and rs:
            print(f"  {pc:x} {'lw' if op == 35 else 'sw'} {R[rt]} [{(regs[rs] + si) & 0xFFFFFFFF:#x}]")
        elif x == 0x03E00008:
            print(f"  {pc:x} return")
