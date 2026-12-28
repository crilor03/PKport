"""Static recompiler: translates the user's own PS2 executable into C++.

Usage: python -I recompile.py <elf> <survey.json> <out_dir> [n_files]

Every reachable instruction becomes ordinary C++ operating on a register
context, which clang compiles to x64. No instruction is decoded at run time.
The generated files derive from the game and must never be distributed.
"""
import bisect
import collections
import json
import struct
import sys
from pathlib import Path

ELF, SURVEY, OUT = sys.argv[1:4]
NFILES = int(sys.argv[4]) if len(sys.argv) > 4 else 64
d = open(ELF, "rb").read()
ENTRY, = struct.unpack_from("<I", d, 24)
_, OFF, BASE, _, SIZE, MEMSZ, _, _ = struct.unpack_from("<8I", d, struct.unpack_from("<I", d, 28)[0])
W = struct.unpack_from(f"<{SIZE // 4}I", d, OFF)
sv = json.load(open(SURVEY))
code = set()
for a, b in sv["code_runs"]:
    code.update(range(a, b + 4, 4))
unhandled = collections.Counter()
overrides = {}                  # address -> native replacement
for line in open(Path(__file__).resolve().parents[2] / "engine/guest/overrides.txt", encoding="utf-8"):
    line = line.split("#")[0].split()
    if line:
        overrides[int(line[0], 16)] = line[1]    # "+name" runs before the original instead of replacing it; "?name" replaces it when it says so


def word(pc):
    return W[(pc - BASE) >> 2]


def s16(x):
    return x - 0x10000 if x & 0x8000 else x


def G(n, f="ud"):        # read
    return "0" if n == 0 else f"c.r[{n}].{f}[0]"


def addr(rs, imm):
    i = s16(imm)
    return f"({G(rs, 'uw')}{'+' if i >= 0 else '-'}{abs(i):#x}u)"


class Br:
    """Decoded control transfer."""
    def __init__(s, kind, cond=None, target=None, likely=False, link=0, reg=None):
        s.kind, s.cond, s.target, s.likely, s.link, s.reg = kind, cond, target, likely, link, reg


def branch(pc):
    w = word(pc)
    op, rs, rt, rd, fn = w >> 26, (w >> 21) & 31, (w >> 16) & 31, (w >> 11) & 31, w & 63
    t = (pc + 4 + s16(w & 0xFFFF) * 4) & 0xFFFFFFFF
    a, b = G(rs, "sd"), G(rt, "sd")
    if op == 0 and fn == 8:
        return Br("ret" if rs == 31 else "jr", reg=rs)
    if op == 0 and fn == 9:
        return Br("jalr", link=rd, reg=rs)
    if op in (2, 3):
        tt = ((pc + 4) & 0xF0000000) | (w & 0x3FFFFFF) << 2
        return Br("j" if op == 2 else "jal", target=tt, link=31)
    if op == 1 and rt in (0, 1, 2, 3, 16, 17, 18, 19):
        return Br("b", f"{a}{'>=' if rt & 1 else '<'}0", t, bool(rt & 2), 31 if rt & 16 else 0)
    if op in (4, 5, 20, 21):
        if op == 4 and rs == rt:
            return Br("b", "true", t)
        return Br("b", f"{a}{'!=' if op & 1 else '=='}{b}", t, op >= 20)
    if op in (6, 7, 22, 23):
        return Br("b", f"{a}{'>' if op & 1 else '<='}0", t, op >= 20)
    if op == 0x11 and rs == 8:
        return Br("b", "c.fcc" if rt & 1 else "!c.fcc", t, bool(rt & 2))
    if op == 0x10 and rs == 8:       # DMA completion condition
        return Br("b", "rt_cpcond0(c)" if rt & 1 else "!rt_cpcond0(c)", t, bool(rt & 2))
    return None


P = "xyzw"


def vu(w):
    fn, dest = w & 63, (w >> 21) & 15
    ft, fs, fd = (w >> 16) & 31, (w >> 11) & 31, (w >> 6) & 31
    lanes = [i for i in range(4) if dest & (8 >> i)]
    if fn < 0x3C:
        def op3(e, dst=f"c.vf[{fd}]"):
            if fd == 0:
                return ";"
            body = "".join(f"t.f[{i}]=vfix({e(i)});" for i in lanes)
            return f"{{V128 t={dst};{body}{dst}=t;}}"
        S = lambda i: f"vin(c.vf[{fs}].f[{i}])"
        T = lambda i: f"vin(c.vf[{ft}].f[{i}])"
        A = lambda i: f"c.vacc.f[{i}]"
        bc = w & 3
        if fn < 0x04: return op3(lambda i: f"{S(i)}+{T(bc)}")
        if fn < 0x08: return op3(lambda i: f"{S(i)}-{T(bc)}")
        if fn < 0x0C: return op3(lambda i: f"{A(i)}+vfix({S(i)}*{T(bc)})")
        if fn < 0x10: return op3(lambda i: f"{A(i)}-vfix({S(i)}*{T(bc)})")
        if 0x10 <= fn < 0x14: return op3(lambda i: f"fmax_({S(i)},{T(bc)})")
        if 0x14 <= fn < 0x18: return op3(lambda i: f"fmin_({S(i)},{T(bc)})")
        if 0x18 <= fn < 0x1C: return op3(lambda i: f"{S(i)}*{T(bc)}")
        if fn == 0x1C: return op3(lambda i: f"{S(i)}*c.vq")
        if fn == 0x20: return op3(lambda i: f"{S(i)}+c.vq")
        if fn == 0x28: return op3(lambda i: f"{S(i)}+{T(i)}")
        if fn == 0x29: return op3(lambda i: f"{A(i)}+vfix({S(i)}*{T(i)})")
        if fn == 0x2A: return op3(lambda i: f"{S(i)}*{T(i)}")
        if fn == 0x2C: return op3(lambda i: f"{S(i)}-{T(i)}")
        if fn == 0x2E:
            lanes = [0, 1, 2]
            return op3(lambda i: f"{A(i)}-vfix({S((i + 1) % 3)}*{T((i + 2) % 3)})")
        if fn == 0x38: return f"rt_vcallms(c,{((w >> 6) & 0x7FFF) * 8:#x});"
        return None
    x = ((w >> 4) & 0x7C) | (w & 3)
    S = lambda i: f"vin(c.vf[{fs}].f[{i}])"
    T = lambda i: f"vin(c.vf[{ft}].f[{i}])"

    def acc(e, ls=None):
        return "{V128 t=c.vacc;" + "".join(f"t.f[{i}]=vfix({e(i)});" for i in (ls or lanes)) + "c.vacc=t;}"
    bc, fsf, ftf = w & 3, (w >> 21) & 3, (w >> 23) & 3
    if x < 0x04: return acc(lambda i: f"{S(i)}+{T(bc)}")
    if x < 0x08: return acc(lambda i: f"{S(i)}-{T(bc)}")
    if x < 0x0C: return acc(lambda i: f"c.vacc.f[{i}]+vfix({S(i)}*{T(bc)})")
    if x < 0x10: return acc(lambda i: f"c.vacc.f[{i}]-vfix({S(i)}*{T(bc)})")
    if 0x10 <= x < 0x18:                       # fixed point with 0, 4, 12 or 15 fraction bits
        if ft == 0: return ";"
        k = float(1 << (0, 4, 12, 15)[bc])
        e = (lambda i: f"t.f[{i}]=(float)(s32)c.vf[{fs}].u[{i}]/{k}f;") if x < 0x14 else \
            (lambda i: f"t.u[{i}]=cvtw({S(i)}*{k}f);")
        return f"{{V128 t=c.vf[{ft}];" + "".join(e(i) for i in lanes) + f"c.vf[{ft}]=t;}}"
    if 0x18 <= x < 0x1C: return acc(lambda i: f"{S(i)}*{T(bc)}")
    if x == 0x2E: return acc(lambda i: f"{S((i + 1) % 3)}*{T((i + 2) % 3)}", [0, 1, 2])
    if x in (0x2F, 0x3B): return ";"
    if x in (0x30, 0x31):
        if ft == 0: return ";"
        k = x & 1
        return f"{{V128 s=c.vf[{fs}];" + "".join(f"c.vf[{ft}].u[{i}]=s.u[{(i + k) % 4}];" for i in lanes) + "}"
    if x == 0x34:
        b = f"{{V128 s=rt_vu0_load(c.vi[{fs & 15}]);"
        b += "".join(f"c.vf[{ft}].u[{i}]=s.u[{i}];" for i in lanes) if ft else ""
        return b + (f"c.vi[{fs & 15}]++;" if fs & 15 else "") + "}"
    if x == 0x35:
        return f"rt_vu0_store(c.vi[{ft & 15}],c.vf[{fs}],{dest});" + (f"c.vi[{ft & 15}]++;" if ft & 15 else "")
    if x == 0x38: return f"c.vq=fdiv({S(fsf)},{T(ftf)});"
    if x == 0x39: return f"c.vq=fsqrt({T(ftf)});"
    if x == 0x3A: return f"c.vq=fdiv({S(fsf)},fsqrt({T(ftf)}));"
    return None


def fpu(w):
    fn, ft, fs, fd = w & 63, (w >> 16) & 31, (w >> 11) & 31, (w >> 6) & 31
    S, T, D = f"fin(c.f[{fs}].f)", f"fin(c.f[{ft}].f)", f"c.f[{fd}].f"
    return {
        0: f"{D}=ffix({S}+{T});", 1: f"{D}=ffix({S}-{T});", 2: f"{D}=ffix({S}*{T});", 3: f"{D}=fdiv({S},{T});",
        4: f"{D}=fsqrt({T});", 5: f"c.f[{fd}].u=c.f[{fs}].u&0x7fffffffu;", 6: f"c.f[{fd}].u=c.f[{fs}].u;",
        7: f"c.f[{fd}].u=c.f[{fs}].u^0x80000000u;", 22: f"{D}=fdiv({S},fsqrt({T}));",
        24: f"c.acc=ffix({S}+{T});", 25: f"c.acc=ffix({S}-{T});", 26: f"c.acc=ffix({S}*{T});",
        28: f"{D}=ffix(c.acc+ffix({S}*{T}));", 29: f"{D}=ffix(c.acc-ffix({S}*{T}));",
        30: f"c.acc=ffix(c.acc+ffix({S}*{T}));", 31: f"c.acc=ffix(c.acc-ffix({S}*{T}));",
        36: f"c.f[{fd}].u=cvtw({S});",
        40: f"{D}=fmax_({S},{T});", 41: f"{D}=fmin_({S},{T});",
        48: "c.fcc=false;", 50: f"c.fcc={S}=={T};", 52: f"c.fcc={S}<{T};", 54: f"c.fcc={S}<={T};",
    }.get(fn)


def mmi(w):
    fn, sa = w & 63, (w >> 6) & 31
    rs, rt, rd = (w >> 21) & 31, (w >> 16) & 31, (w >> 11) & 31
    if fn == 0:
        return f"mul_madd(c,{rd},{G(rs, 'sw')},{G(rt, 'sw')});"
    if fn == 24:
        return f"mul_mult1(c,{rd},{G(rs, 'sw')},{G(rt, 'sw')});"
    if fn in (16, 18):
        return f"c.r[{rd}].ud[0]=c.{'hi' if fn == 16 else 'lo'}[1];" if rd else ";"
    if fn in (17, 19):
        return f"c.{'hi' if fn == 17 else 'lo'}[1]={G(rs)};"
    if fn in (26, 27):
        return f"{'div_s' if fn == 26 else 'div_u'}(c,1,{G(rs, 'uw')},{G(rt, 'uw')});"
    if fn in (52, 54, 55):
        o = {52: "psllh", 54: "psrlh", 55: "psrah"}[fn]
        return f"c.r[{rd}]={o}(c.r[{rt}],{sa & 15});" if rd else ";"
    name = {
        (8, 1): "psubw", (8, 4): "paddh", (8, 5): "psubh", (8, 6): "pcgth", (8, 7): "pmaxh", (8, 0): "paddw",
        (8, 9): "psubb", (8, 8): "paddb", (8, 18): "pextlw", (8, 22): "pextlh", (8, 26): "pextlb", (8, 27): "ppacb",
        (0x28, 7): "pminh", (0x28, 18): "pextuw", (0x28, 22): "pextuh", (0x28, 24): "paddub", (0x28, 26): "pextub",
        (9, 14): "pcpyld", (9, 18): "pand", (9, 19): "pxor",
        (0x29, 14): "pcpyud", (0x29, 18): "por", (0x29, 19): "pnor",
    }.get((fn, sa))
    if name:
        return f"c.r[{rd}]={name}(c.r[{rs}],c.r[{rt}]);" if rd else ";"
    if (fn, sa) == (0x28, 27):
        return f"c.r[{rd}]=qfsrv(c.r[{rs}],c.r[{rt}],c.sa);" if rd else ";"
    if (fn, sa) == (0x29, 27):
        return f"c.r[{rd}]=pcpyh(c.r[{rt}]);" if rd else ";"
    return None


def plain(pc):
    """C++ for a non-branch instruction."""
    w = word(pc)
    if w == 0:
        return ""
    op, rs, rt, rd = w >> 26, (w >> 21) & 31, (w >> 16) & 31, (w >> 11) & 31
    sa, fn, imm = (w >> 6) & 31, w & 63, w & 0xFFFF
    si = s16(imm)

    def r(n, e):
        return f"c.r[{n}].ud[0]={e};" if n else ";"

    def r32(n, e):
        return f"c.r[{n}].sd[0]=(s32)({e});" if n else ";"
    a32, b32, a, b = G(rs, "uw"), G(rt, "uw"), G(rs), G(rt)
    sa64, sb64 = G(rs, "sd"), G(rt, "sd")
    if op == 0:
        return {
            0: r32(rd, f"{b32}<<{sa}"), 2: r32(rd, f"(u32){b32}>>{sa}"), 3: r32(rd, f"{G(rt, 'sw')}>>{sa}"),
            4: r32(rd, f"{b32}<<({a32}&31)"), 6: r32(rd, f"(u32){b32}>>({a32}&31)"),
            7: r32(rd, f"{G(rt, 'sw')}>>({a32}&31)"),
            10: f"if({b}==0){r(rd, a)}", 11: f"if({b}!=0){r(rd, a)}",
            12: f"c.pc={pc + 4:#x}u;rt_syscall(c);", 13: f"rt_break(c,{pc:#x}u);", 15: "",
            16: r(rd, "c.hi[0]"), 17: f"c.hi[0]={a};", 18: r(rd, "c.lo[0]"), 19: f"c.lo[0]={a};",
            20: r(rd, f"(u64){b}<<({a32}&63)"), 22: r(rd, f"(u64){b}>>({a32}&63)"),
            23: r(rd, f"(u64)((s64){sb64}>>({a32}&63))"),
            24: f"mul_mult(c,{rd},{G(rs, 'sw')},{G(rt, 'sw')});", 25: f"mul_multu(c,{rd},{a32},{b32});",
            26: f"div_s(c,0,{a32},{b32});", 27: f"div_u(c,0,{a32},{b32});",
            32: r32(rd, f"{a32}+{b32}"), 33: r32(rd, f"{a32}+{b32}"),
            34: r32(rd, f"{a32}-{b32}"), 35: r32(rd, f"{a32}-{b32}"),
            36: r(rd, f"{a}&{b}"), 37: r(rd, f"{a}|{b}"), 38: r(rd, f"{a}^{b}"), 39: r(rd, f"~((u64){a}|{b})"),
            40: r(rd, "c.sa"), 41: f"c.sa={a32};",
            42: r(rd, f"(s64){sa64}<(s64){sb64}"), 43: r(rd, f"(u64){a}<(u64){b}"),
            44: r(rd, f"{a}+{b}"), 45: r(rd, f"{a}+{b}"), 46: r(rd, f"(u64){a}-{b}"), 47: r(rd, f"(u64){a}-{b}"),
            56: r(rd, f"(u64){b}<<{sa}"), 58: r(rd, f"(u64){b}>>{sa}"), 59: r(rd, f"(u64)((s64){sb64}>>{sa})"),
            60: r(rd, f"(u64){b}<<{sa + 32}"), 62: r(rd, f"(u64){b}>>{sa + 32}"),
            63: r(rd, f"(u64)((s64){sb64}>>{sa + 32})"),
        }.get(fn)
    if op == 1:
        if rt == 24: return f"c.sa=({a32}&15)^{imm & 15};"
        if rt == 25: return f"c.sa=(({a32}&7)^{imm & 7})*2;"
        return None
    ad = addr(rs, imm)
    if op in (8, 9): return r32(rt, f"{a32}+{si & 0xFFFFFFFF:#x}u")
    if op in (24, 25): return r(rt, f"{a}+(u64)(s64){si}")
    if op == 10: return r(rt, f"(s64){sa64}<(s64){si}")
    if op == 11: return r(rt, f"(u64){a}<(u64)(s64){si}")
    if op == 12: return r(rt, f"{a}&{imm:#x}u")
    if op == 13: return r(rt, f"{a}|{imm:#x}u")
    if op == 14: return r(rt, f"{a}^{imm:#x}u")
    if op == 15: return r32(rt, f"{imm << 16:#x}u")
    load = {32: "s8", 33: "s16", 35: "s32", 36: "u8", 37: "u16", 39: "u32", 55: "u64"}
    if op in load:
        t = load[op]
        e = f"rd<{t}>({ad})"
        return f"c.r[{rt}].{'sd' if t[0] == 's' else 'ud'}[0]={e};" if rt else f"(void){e};"
    if op in (40, 41, 43, 63):
        t = {40: "u8", 41: "u16", 43: "u32", 63: "u64"}[op]
        return f"wr<{t}>({ad},({t}){b});"
    if op == 30: return f"c.r[{rt}]=rd<R128>({ad}&~15u);" if rt else ";"
    if op == 31: return f"wr<R128>({ad}&~15u,c.r[{rt}]);"
    if op in (26, 27, 34, 38):
        return f"{ {26: 'ldl', 27: 'ldr', 34: 'lwl', 38: 'lwr'}[op]}(c,{rt},{ad});"
    if op in (42, 44, 45, 46):
        return f"{ {42: 'swl', 44: 'sdl', 45: 'sdr', 46: 'swr'}[op]}(c,{rt},{ad});"
    if op in (47, 51): return ""
    if op == 49: return f"c.f[{rt}].u=rd<u32>({ad});"
    if op == 57: return f"wr<u32>({ad},c.f[{rt}].u);"
    if op == 54: return f"c.vf[{rt}]=rd<V128>({ad}&~15u);" if rt else ";"
    if op == 62: return f"wr<V128>({ad}&~15u,c.vf[{rt}]);"
    if op == 0x10:
        if rs == 0: return r32(rt, f"rt_mfc0(c,{rd})")
        if rs == 4: return f"rt_mtc0(c,{rd},{b32});"
        if rs == 16 and fn in (56, 57): return f"rt_int_enable(c,{'true' if fn == 56 else 'false'});"
        return None
    if op == 0x11:
        if rs == 0: return r32(rt, f"c.f[{rd}].u")
        if rs == 4: return f"c.f[{rd}].u={b32};"
        if rs == 2: return r32(rt, "c.fcc?0x01800001u:0x01000001u" if rd == 31 else "0x2e30u")
        if rs == 6: return f"c.fcc=({b32}>>23)&1;" if rd == 31 else ";"
        if rs == 16: return fpu(w)
        if rs == 20 and fn == 32: return f"c.f[{sa}].f=(float)(s32)c.f[{rd}].u;"
        return None
    if op == 0x12:
        if rs & 16: return vu(w)
        if rs == 1: return f"memcpy(&c.r[{rt}],&c.vf[{rd}],16);" if rt else ";"
        if rs == 5: return f"memcpy(&c.vf[{rd}],&c.r[{rt}],16);" if rd else ";"
        if rs == 2: return r32(rt, f"rt_cfc2(c,{rd})")
        if rs == 6: return f"rt_ctc2(c,{rd},{b32});"
        return None
    if op == 0x1C: return mmi(w)
    return None


def simple(pc):
    s = plain(pc)
    if s is None:
        unhandled[f"{word(pc):#010x}"] += 1
        return f"rt_unhandled(c,{pc:#x}u,{word(pc):#x}u);"
    return s


# --- function partition -----------------------------------------------------
lo, hi = min(code), max(code) + 4
pointed = {w for w in W if lo <= w < hi and w in code}
regs = {}
for pc in sorted(code):         # addresses materialised with LUI + ADDIU/ORI
    w = word(pc)
    op, rs, rt = w >> 26, (w >> 21) & 31, (w >> 16) & 31
    if op == 15:
        regs[rt] = (w & 0xFFFF) << 16
    elif op in (9, 13) and rs in regs:
        v = (regs[rs] + (s16(w & 0xFFFF) if op == 9 else w & 0xFFFF)) & 0xFFFFFFFF
        if v in code:
            pointed.add(v)
starts = {f for f in sv["functions"] if f in code} | {ENTRY} | set(overrides)
for p in pointed:               # pointer to something with a stack-frame prologue
    if word(p) >> 16 == 0x27BD and word(p) & 0x8000:
        starts.add(p)
for a, _b in sv["code_runs"]:
    starts.add(a)
jumps = [(p, b.target) for p in sorted(code) if (b := branch(p)) and b.kind in ("b", "j") and b.target in code]
while True:                     # tail jumps into another function make a new function
    order = sorted(starts)
    own = lambda a: bisect.bisect_right(order, a)
    new = {t for p, t in jumps if t not in starts and own(p) != own(t)}
    if not new:
        break
    starts |= new
nxt = dict(zip(order, order[1:] + [hi]))
entries = {}                    # address -> function start


def emit(f):
    end = nxt[f]
    pcs = [p for p in range(f, end, 4) if p in code]
    labels, brs = {p for p in pointed if f <= p < end}, {}
    for p in pcs:
        b = branch(p)
        if b:
            brs[p] = b
            if b.target is not None and b.kind != "jal" and f <= b.target < end and b.target in code:
                labels.add(b.target)
            if b.kind in ("jal", "jalr", "b"):
                labels.add(p + 8)
    local = {p for p in labels if p in code and f <= p < end}
    alt = sorted((pointed & local) | {f})
    for p in alt:
        entries[p] = f
    uses_jr = any(b.kind == "jr" for b in brs.values())
    o = [f"void f_{f:x}(Ctx& c,u32 pc){{"]
    if f in overrides:
        o.append(f"if(pc=={f:#x}u){overrides[f][1:]}(c);" if overrides[f][0] == "+" else f"if(pc=={f:#x}u&&{overrides[f][1:]}(c))return;" if overrides[f][0] == "?" else f"if(pc=={f:#x}u)return {overrides[f]}(c);")
    sw = "switch(pc){" + "".join(f"case {p:#x}u:goto L{p:x};" for p in alt if p != f) + \
        f"case {f:#x}u:break;default:return rt_dispatch(c,pc);}}"
    if uses_jr:
        o.append("again:")
    if len(alt) > 1 or uses_jr:
        o.append(sw)

    def go(t, here):
        if t in local:
            return (f"{{POLL(c,{t:#x}u);goto L{t:x};}}" if t <= here else f"goto L{t:x};")
        if t == f:
            return f"{{POLL(c,{t:#x}u);goto L{f:x};}}"
        return f"{{rt_tail(c,{t:#x}u);return;}}" if t not in starts else f"{{f_{t:x}(c,{t:#x}u);return;}}"
    if any(b.target == f and b.kind in ("b", "j") for b in brs.values()) or uses_jr:
        local.add(f)
    skip, prev_end = None, False
    for i, p in enumerate(pcs):
        lab = p in local
        if skip == p:                      # delay slot already emitted with its branch
            skip = None
            if not lab or p == f:
                continue
            # Also reachable on its own: keep a separate copy, bypassed by the normal path.
            after = go(p + 8 - 4, p) if (p + 4) in code else "rt_fall(c,0);"
            o.append(f"goto S{p:x};L{p:x}:;{simple(p) if p not in brs else ''}S{p:x}:;")
            continue
        if lab:
            o.append(f"L{p:x}:;")
        b = brs.get(p)
        if not b:
            s = simple(p)
            if s:
                o.append(s)
            if p + 4 not in code or p + 4 >= end:
                o.append(f"{{rt_tail(c,{p + 4:#x}u);return;}}")
            continue
        ds = simple(p + 4) if p + 4 in code and not branch(p + 4) else ""
        link = f"c.r[{b.link}].ud[0]={p + 8:#x}u;" if b.link else ""
        cont = "" if p + 8 in code and p + 8 < end else f"{{rt_tail(c,{p + 8:#x}u);return;}}"
        if b.kind == "ret":
            o.append(f"{ds}return;")
        elif b.kind == "jr":
            o.append(f"pc={G(b.reg, 'uw')};{ds}goto again;")
        elif b.kind == "jalr":
            o.append(f"{{u32 t={G(b.reg, 'uw')};{link}{ds}rt_dispatch(c,t);}}{cont}")
        elif b.kind == "jal":
            call = f"f_{b.target:x}(c,{b.target:#x}u);" if b.target in starts else f"rt_dispatch(c,{b.target:#x}u);"
            o.append(f"{link}{ds}{call}{cont}")
        elif b.kind == "j":
            o.append(f"{ds}{go(b.target, p)}")
        elif b.link:
            o.append(f"{{bool t={b.cond};{link}{ds}if(t)rt_dispatch(c,{b.target:#x}u);}}{cont}")
        elif b.likely:
            o.append(f"if({b.cond}){{{ds}{go(b.target, p)}}}{cont}")
        elif b.cond == "true":
            o.append(f"{ds}{go(b.target, p)}")
        elif not ds:
            o.append(f"if({b.cond}){go(b.target, p)}{cont}")
        else:
            o.append(f"{{bool t={b.cond};{ds}if(t){go(b.target, p)}}}{cont}")
        skip = p + 4
    o.append("}")
    return "\n".join(o)


out = Path(OUT)
out.mkdir(parents=True, exist_ok=True)


def save(name, text):         # unchanged files keep their date, so they are not recompiled
    p = out / name
    if not p.exists() or p.read_text() != text:
        p.write_text(text)


bodies = [(f, emit(f)) for f in order]
total = sum(len(b) for _, b in bodies)
save("functions.h",
    '#pragma once\n#include "guest.h"\n' + "\n".join(f"void f_{f:x}(Ctx&,u32);" for f in order) + "\n"
    + "".join(f"{'bool' if n[0] == '?' else 'void'} {n.lstrip('+?')}(Ctx&);\n" for n in sorted(set(overrides.values()))))
files, cur, size = [], [], 0
for f, b in bodies:
    cur.append(b)
    size += len(b)
    if size > total / NFILES:
        files.append(cur)
        cur, size = [], 0
if cur:
    files.append(cur)
for old in sorted(out.glob("code_*.cpp"))[len(files):]:
    old.unlink()
for i, bs in enumerate(files):
    save(f"code_{i:03}.cpp", '#include "functions.h"\n' + "\n".join(bs) + "\n")
tab = ['#include "functions.h"', "const DispatchEntry g_dispatch[]={"]
tab += [f"{{{a:#x}u,f_{f:x}}}," for a, f in sorted(entries.items())]
tab += ["};", f"const u32 g_dispatch_count={len(entries)};",
        f"const u32 g_entry={ENTRY:#x}u,g_image_base={BASE:#x}u,g_image_offset={OFF:#x}u,"
        f"g_image_size={SIZE:#x}u,g_image_end={BASE + MEMSZ:#x}u,g_text_lo={lo:#x}u,g_text_hi={hi:#x}u;"]
save("dispatch.cpp", "\n".join(tab) + "\n")
print(f"functions {len(order)}  dispatch entries {len(entries)}  files {len(files)}  source {total / 1e6:.1f} MB")
print("untranslated instruction words:", sum(unhandled.values()), dict(unhandled))
