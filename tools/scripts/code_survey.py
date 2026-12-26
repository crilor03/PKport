"""Reachability survey of the PS2 executable, to scope a static recompiler.

Usage: python -I code_survey.py <elf> <out.json>
Follows control flow from the entry point, direct calls, code addresses built
with LUI/ADDIU and code pointers stored in data. Nothing is executed.
"""
import collections
import json
import struct
import sys

d = open(sys.argv[1], "rb").read()
ENTRY, = struct.unpack_from("<I", d, 24)
_, OFF, BASE, _, SIZE, MEM, _, _ = struct.unpack_from("<8I", d, struct.unpack_from("<I", d, 28)[0])
W = struct.unpack_from(f"<{SIZE // 4}I", d, OFF)
END = BASE + SIZE

SPECIAL = dict(zip(range(64), (
    "SLL ? SRL SRA SLLV ? SRLV SRAV JR JALR MOVZ MOVN SYSCALL BREAK ? SYNC "
    "MFHI MTHI MFLO MTLO DSLLV ? DSRLV DSRAV MULT MULTU DIV DIVU ? ? ? ? "
    "ADD ADDU SUB SUBU AND OR XOR NOR MFSA MTSA SLT SLTU DADD DADDU DSUB DSUBU "
    "TGE TGEU TLT TLTU TEQ ? TNE ? DSLL ? DSRL DSRA DSLL32 ? DSRL32 DSRA32").split()))
REGIMM = {0: "BLTZ", 1: "BGEZ", 2: "BLTZL", 3: "BGEZL", 16: "BLTZAL", 17: "BGEZAL",
          18: "BLTZALL", 19: "BGEZALL", 24: "MTSAB", 25: "MTSAH"}
MAIN = {2: "J", 3: "JAL", 4: "BEQ", 5: "BNE", 6: "BLEZ", 7: "BGTZ", 8: "ADDI", 9: "ADDIU", 10: "SLTI",
        11: "SLTIU", 12: "ANDI", 13: "ORI", 14: "XORI", 15: "LUI", 20: "BEQL", 21: "BNEL", 22: "BLEZL",
        23: "BGTZL", 24: "DADDI", 25: "DADDIU", 26: "LDL", 27: "LDR", 30: "LQ", 31: "SQ", 32: "LB",
        33: "LH", 34: "LWL", 35: "LW", 36: "LBU", 37: "LHU", 38: "LWR", 39: "LWU", 40: "SB", 41: "SH",
        42: "SWL", 43: "SW", 44: "SDL", 45: "SDR", 46: "SWR", 47: "CACHE", 49: "LWC1", 51: "PREF",
        54: "LQC2", 55: "LD", 57: "SWC1", 62: "SQC2", 63: "SD"}
MMI = {0: "MADD", 1: "MADDU", 4: "PLZCW", 16: "MFHI1", 17: "MTHI1", 18: "MFLO1", 19: "MTLO1", 24: "MULT1",
       25: "MULTU1", 26: "DIV1", 27: "DIVU1", 32: "MADD1", 33: "MADDU1", 48: "PMFHL", 49: "PMTHL",
       52: "PSLLH", 54: "PSRLH", 55: "PSRAH", 60: "PSLLW", 62: "PSRLW", 63: "PSRAW"}
MMI0 = dict(zip(range(32), ("PADDW PSUBW PCGTW PMAXW PADDH PSUBH PCGTH PMAXH PADDB PSUBB PCGTB ? ? ? ? ? "
    "PADDSW PSUBSW PEXTLW PPACW PADDSH PSUBSH PEXTLH PPACH PADDSB PSUBSB PEXTLB PPACB ? ? PEXT5 PPAC5").split()))
MMI1 = {1: "PABSW", 2: "PCEQW", 3: "PMINW", 4: "PADSBH", 5: "PABSH", 6: "PCEQH", 7: "PMINH", 10: "PCEQB",
        16: "PADDUW", 17: "PSUBUW", 18: "PEXTUW", 20: "PADDUH", 21: "PSUBUH", 22: "PEXTUH", 24: "PADDUB",
        25: "PSUBUB", 26: "PEXTUB", 27: "QFSRV"}
MMI2 = {0: "PMADDW", 2: "PSLLVW", 3: "PSRLVW", 4: "PMSUBW", 8: "PMFHI", 9: "PMFLO", 10: "PINTH", 12: "PMULTW",
        13: "PDIVW", 14: "PCPYLD", 16: "PMADDH", 17: "PHMADH", 18: "PAND", 19: "PXOR", 20: "PMSUBH",
        21: "PHMSBH", 26: "PEXEH", 27: "PREVH", 28: "PMULTH", 29: "PDIVBW", 30: "PEXEW", 31: "PROT3W"}
MMI3 = {0: "PMADDUW", 3: "PSRAVW", 8: "PMTHI", 9: "PMTLO", 10: "PINTEH", 12: "PMULTUW", 13: "PDIVUW",
        14: "PCPYUD", 18: "POR", 19: "PNOR", 26: "PEXCH", 27: "PCPYH", 30: "PEXCW"}
FPU_S = {0: "ADD", 1: "SUB", 2: "MUL", 3: "DIV", 4: "SQRT", 5: "ABS", 6: "MOV", 7: "NEG", 22: "RSQRT", 24: "ADDA",
         25: "SUBA", 26: "MULA", 28: "MADD", 29: "MSUB", 30: "MADDA", 31: "MSUBA", 36: "CVT_W", 40: "MAX",
         41: "MIN", 48: "C_F", 50: "C_EQ", 52: "C_LT", 54: "C_LE"}


def name(w):
    op, rs, rt, fn, sa = w >> 26, (w >> 21) & 31, (w >> 16) & 31, w & 63, (w >> 6) & 31
    if w == 0:
        return "NOP"
    if op == 0:
        return SPECIAL.get(fn, "?")
    if op == 1:
        return REGIMM.get(rt, "?")
    if op == 0x1C:
        t = {8: MMI0, 0x28: MMI1, 9: MMI2, 0x29: MMI3}.get(fn)
        n = (t.get(sa, "?") if t else MMI.get(fn, "?"))
        return "?" if n == "?" else "MMI." + n
    if op == 0x10:
        if rs in (0, 4):
            return ("MFC0" if rs == 0 else "MTC0") + f".{(w >> 11) & 31}"
        if rs == 8:
            return "BC0"
        return {1: "TLBR", 2: "TLBWI", 6: "TLBWR", 8: "TLBP", 24: "ERET", 56: "EI", 57: "DI"}.get(fn, "?") \
            if rs == 16 else "?"
    if op == 0x11:
        if rs == 16:
            return "FPU." + FPU_S[fn] if fn in FPU_S else "?"
        if rs == 20:
            return "FPU.CVT_S" if fn == 32 else "?"
        return {0: "MFC1", 2: "CFC1", 4: "MTC1", 6: "CTC1", 8: "BC1"}.get(rs, "?")
    if op == 0x12:
        if rs & 16:
            if fn >= 0x3C:
                return f"VU0.special2_{((w >> 4) & 0x7C) | (w & 3):02x}"
            return f"VU0.special1_{fn:02x}"
        return {1: "QMFC2", 2: "CFC2", 5: "QMTC2", 6: "CTC2", 8: "BC2"}.get(rs, "?")
    return MAIN.get(op, "?")


def s16(x):
    return x - 0x10000 if x & 0x8000 else x


COND = {"BEQ", "BNE", "BLEZ", "BGTZ", "BEQL", "BNEL", "BLEZL", "BGTZL", "BC0", "BC1", "BC2"} | \
    {n for k, n in REGIMM.items() if k < 24}
# visited holds addresses walked in sequence; code also holds delay slots, which
# must stay walkable because they can be branch targets themselves.
code, visited, funcs, bad = set(), set(), {ENTRY}, {}
work = [ENTRY]


def inside(a):
    return BASE <= a < END and not a & 3


def track(w, n, hi):
    """Record addresses materialised with LUI followed by ADDIU/ORI."""
    rs, rt, imm = (w >> 21) & 31, (w >> 16) & 31, w & 0xFFFF
    if n == "LUI":
        hi[rt] = imm << 16
    elif n in ("ADDIU", "ORI") and rs in hi:
        taken.add((hi[rs] + (s16(imm) if n == "ADDIU" else imm)) & 0xFFFFFFFF)


def follow(start):
    """Mark code reachable from start; return newly seen call targets."""
    todo, calls = [start], set()
    while todo:
        pc = todo.pop()
        hi = {}
        while inside(pc) and pc not in visited:
            w = W[(pc - BASE) // 4]
            n = name(w)
            if n == "?":
                bad[pc] = w
                break
            code.add(pc)
            visited.add(pc)
            rs, rt, imm = (w >> 21) & 31, (w >> 16) & 31, w & 0xFFFF
            track(w, n, hi)
            if (n in ("J", "JAL", "JR", "JALR") or n in COND) and inside(pc + 4):
                ds = W[(pc + 4 - BASE) // 4]     # the delay slot executes too
                track(ds, name(ds), hi)
            if n in ("J", "JAL"):
                t = ((pc + 4) & 0xF0000000) | (w & 0x3FFFFFF) << 2
                code.add(pc + 4)
                if n == "JAL":
                    calls.add(t)
                else:
                    todo.append(t)
                    break
                pc += 8
                continue
            if n == "JR":
                code.add(pc + 4)
                break
            if n in COND:
                code.add(pc + 4)
                todo.append(pc + 4 + s16(imm) * 4)
                if n == "BEQ" and rs == rt:
                    break
                pc += 8
                continue
            pc += 4
    return calls


taken = set()


def drain():
    while work:
        for t in follow(work.pop()):
            if inside(t) and t not in funcs:
                funcs.add(t)
                work.append(t)


drain()
direct = len(code)
text_hi = max(code)
# C++ constructors of the sound engine: a pointer table whose code sits after the data
# (SLUS-20478 v1.00). Kept out of text_hi so that data is not mistaken for code.
CTORS = range(0x35E880, 0x35E8E0, 4)
for a in CTORS:
    funcs.add(W[(a - BASE) // 4])
    work.append(W[(a - BASE) // 4])
drain()
# Pointers held in data or built in registers, limited to the text range seen so far.
for _ in range(6):
    before = len(code)
    for i, w in enumerate(W):
        a = BASE + i * 4
        if a not in code and BASE <= w <= text_hi and not w & 3 and w not in code and name(W[(w - BASE) // 4]) != "?":
            work.append(w)
    for t in list(taken):
        if inside(t) and t <= text_hi and t not in code:
            work.append(t)
    drain()
    text_hi = max(c for c in code if c < CTORS[0] - 0x1000)
    if len(code) == before:
        break

# Whatever is still uncovered inside the text range is code too: functions that are
# only reached through addresses computed in ways the tracker cannot follow, or unused
# library routines. Take the first real instruction of each gap as a function start.
swept = 0
for _ in range(400):
    start = None
    known = sorted(c for c in code if c <= text_hi)
    fresh = []
    for a, b in zip(known, known[1:]):
        p = a + 4
        while p < b and W[(p - BASE) // 4] == 0:
            p += 4
        if p < b and p not in bad:
            fresh.append(p)
    if not fresh:
        break
    for p in fresh:
        funcs.add(p)
        work.append(p)
        swept += 1
    drain()
print("functions found by sweeping gaps:", swept)

hist = collections.Counter(name(W[(p - BASE) // 4]) for p in code)
runs, prev = [], None
for p in sorted(code):
    if prev is None or p != prev + 4:
        runs.append([p, p])
    runs[-1][1] = prev = p
hw = collections.Counter()
for t in taken:
    if 0x10000000 <= t < 0x14000000 or 0x11000000 <= t < 0x11010000:
        hw[hex(t)] += 1
print(f"entry {ENTRY:#x} image {BASE:#x}-{END:#x} bss to {BASE + MEM:#x}")
print(f"direct reachability {direct} instrs; with pointers {len(code)}; functions(call targets) {len(funcs)}")
print(f"highest code {text_hi:#x}; invalid decodes reached: {len(bad)}", [(hex(a), hex(w)) for a, w in list(bad.items())[:12]])
print("largest uncovered gaps below text end:")
gaps = [(b[0] - a[1] - 4, a[1] + 4) for a, b in zip(runs, runs[1:])]
print([(hex(a), n) for n, a in sorted(gaps, reverse=True)[:12]], "total", sum(g[0] for g in gaps))
print("distinct instruction kinds:", len(hist))
print(" ".join(f"{k}:{v}" for k, v in sorted(hist.items(), key=lambda x: -x[1])))
print("hardware register addresses built:", dict(hw))
json.dump({"functions": sorted(funcs), "code_runs": runs, "text_hi": text_hi, "hist": hist}, open(sys.argv[2], "w"))
