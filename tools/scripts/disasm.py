"""Annotated disassembly for the main executable or an I/O-processor module.

Usage: python -I disasm.py <elf-or-irx> list [regex]      symbols (modules only)
       python -I disasm.py <elf-or-irx> <start[:end]>...   hex addresses or symbol names
"""
import re
import struct
import sys

d = open(sys.argv[1], "rb").read()
R = "zero at v0 v1 a0 a1 a2 a3 t0 t1 t2 t3 t4 t5 t6 t7 s0 s1 s2 s3 s4 s5 s6 s7 t8 t9 k0 k1 gp sp fp ra".split()
phoff, shoff = struct.unpack_from("<II", d, 28)
shes, shn, shstr = struct.unpack_from("<HHH", d, 46)
phn, = struct.unpack_from("<H", d, 44)
segs = [struct.unpack_from("<8I", d, phoff + 32 * i) for i in range(phn)]
img, base = None, 0
for t, off, va, _, fs, ms, _, _ in segs:
    if t == 1 and fs:
        img, base = bytearray(d[off:off + fs]) + bytes(min(ms - fs, 0x100000) if ms > fs else 0), va
        break
secs = [struct.unpack_from("<10I", d, shoff + i * shes) for i in range(shn)]
cs = lambda b, o: b[o:b.index(b"\0", o)].decode("latin1")
syms, names = [], {}
for s in secs:
    if s[1] == 2 and s[5]:
        st = secs[s[6]][4]
        for o in range(s[4], s[4] + s[5], 16):
            n, v, z, info, _, ndx = struct.unpack_from("<IIIBBH", d, o)
            nm = cs(d, st + n)
            sec = secs[ndx] if 0 < ndx < shn else None
            syms.append((v, z, info & 15, nm))
            if nm and info & 15 in (1, 2):
                names[v] = nm
irx = struct.unpack_from("<H", d, 16)[0] == 0xFF80 or bool(syms)
w32 = lambda a: struct.unpack_from("<I", img, a - base)[0] if base <= a <= base + len(img) - 4 else None
if irx:                                     # import stubs: table magic, name, then jr ra / li zero,index
    for a in range(base, base + len(img) - 20, 4):
        if w32(a) == 0x41E00000:
            lib = bytes(img[a - base + 12:a - base + 20]).split(b"\0")[0].decode("latin1")
            p = a + 20
            while w32(p) == 0x03E00008 and w32(p + 4) >> 16 == 0x2400:
                names[p] = f"{lib}#{w32(p + 4) & 0xFFFF}"
                p += 8
OP = {8: "addi", 9: "addiu", 10: "slti", 11: "sltiu", 12: "andi", 13: "ori", 14: "xori", 25: "daddiu", 26: "ldl", 27: "ldr",
      30: "lq", 31: "sq", 32: "lb", 33: "lh", 34: "lwl", 35: "lw", 36: "lbu", 37: "lhu", 38: "lwr", 39: "lwu", 40: "sb",
      41: "sh", 42: "swl", 43: "sw", 44: "sdl", 45: "sdr", 46: "swr", 47: "cache", 49: "lwc1", 55: "ld", 57: "swc1",
      63: "sd"}
SP = {4: "sllv", 6: "srlv", 7: "srav", 10: "movz", 11: "movn", 16: "mfhi", 18: "mflo", 24: "mult", 25: "multu", 26: "div",
      27: "divu", 32: "add", 33: "addu", 34: "sub", 35: "subu", 36: "and", 37: "or", 38: "xor", 39: "nor", 42: "slt",
      43: "sltu", 45: "daddu", 47: "dsubu"}
SH = {0: "sll", 2: "srl", 3: "sra", 56: "dsll", 58: "dsrl", 59: "dsra", 60: "dsll32", 62: "dsrl32", 63: "dsra32"}
BR = {4: "beq", 5: "bne", 6: "blez", 7: "bgtz", 20: "beql", 21: "bnel", 22: "blezl", 23: "bgtzl"}


def label(a):
    s = names.get(a, "")
    if s:
        return s
    if base <= a < base + len(img):
        t = bytes(img[a - base:a - base + 60]).split(b"\0")[0]
        if len(t) > 3 and all(32 <= c < 127 or c in (9, 10) for c in t):
            return repr(t.decode())
    return ""


def dis(a, end):
    hi = {}
    while a < end:
        w = w32(a)
        if w is None:
            break
        op, rs, rt, rd, sa, fn, im = w >> 26, w >> 21 & 31, w >> 16 & 31, w >> 11 & 31, w >> 6 & 31, w & 63, w & 0xFFFF
        si = im - 0x10000 if im & 0x8000 else im
        note, t = "", f".word {w:#010x}"
        if w == 0:
            a += 4
            continue
        if op == 0:
            if fn in SH: t = f"{SH[fn]} {R[rd]},{R[rt]},{sa}"
            elif fn in (33, 45, 37) and rt == 0:
                t = f"move {R[rd]},{R[rs]}"
                if rs in hi: hi[rd] = hi[rs]
                elif rd in hi: del hi[rd]
            elif fn in SP: t = f"{SP[fn]} {R[rd]},{R[rs]},{R[rt]}"
            elif fn == 8: t = f"jr {R[rs]}"
            elif fn == 9: t = f"jalr {R[rs]}"
            elif fn == 12: t = "syscall"
        elif op == 1: t = f"{ {0: 'bltz', 1: 'bgez', 2: 'bltzl', 3: 'bgezl'}.get(rt, 'regimm')} {R[rs]},{a + 4 + si * 4:x}"
        elif op in (2, 3):
            tt = (a & 0xF0000000) | (w & 0x3FFFFFF) << 2
            t, note = f"{'j' if op == 2 else 'jal'} {tt:x}", names.get(tt, "")
        elif op in BR: t = f"{BR[op]} {R[rs]},{R[rt]},{a + 4 + si * 4:x}"
        elif op == 15:
            t = f"lui {R[rt]},{im:#x}"
            hi[rt] = im << 16
        elif op in (9, 13) and (rs in hi or rs == 0):
            v = (hi.get(rs, 0) + (si if op == 9 else im)) & 0xFFFFFFFF
            t = f"li {R[rt]},{v:#x}"
            note = label(v) if v > 0x40 else ""
            hi[rt] = v
        elif op in OP:
            if op >= 26:
                t = f"{OP[op]} {R[rt] if op not in (49, 57) else 'f' + str(rt)},{si:#x}({R[rs]})"
                if rs in hi and rs:
                    v = (hi[rs] + si) & 0xFFFFFFFF
                    note = f"[{v:#x}] {label(v)}"
            else: t = f"{OP[op]} {R[rt]},{R[rs]},{si:#x}"
            if op < 40 and rt in hi and op not in (26, 27): del hi[rt]
        elif op == 0x1C and fn == 0x18: t = f"mult1 {R[rd]},{R[rs]},{R[rt]}"
        elif op == 0x11: t = f"fpu {w:#010x}"
        head = f"\n{names[a]}:\n" if a in names else ""
        print(f"{head}{a:x}: {t}" + (f"   ; {note}" if note else ""))
        a += 4


if sys.argv[2] == "list":
    rx = re.compile(sys.argv[3] if len(sys.argv) > 3 else ".")
    for v, z, t, n in sorted(syms):
        if n and t in (0, 1, 2) and rx.search(n):
            print(f"{v:6x} {z:5x} {t} {n}")
else:
    rev = {}
    for v, z, t, n in syms:
        rev.setdefault(n, (v, z))
    for arg in sys.argv[2:]:
        s, _, e = arg.partition(":")
        if s in rev:
            s, z = rev[s]
            e = s + (z or 0x200)
        else:
            s, e = int(s, 16), int(e, 16) if e else 0
            if not e:
                e = s
                while w32(e) != 0x03E00008:
                    e += 4
                e += 8
        print(f"== {s:x}-{e:x}")
        dis(s, e)
