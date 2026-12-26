"""Static translator for the game's vertex programs (VU0/VU1 microcode) to C++.

Usage: python -I recompile_vu.py <out.cpp> <folder with .bin/.txt dumps> [elf]

The .bin files are program images written by boot_probe with PK_DUMP_PROGRAMS;
the .txt files list the entry points seen. Extra entry points are read from the
start commands found in the executable's own data.
"""
import re
import struct
import sys
from pathlib import Path

out, src = Path(sys.argv[1]), Path(sys.argv[2])
extra = set()
if len(sys.argv) > 3:
    d = Path(sys.argv[3]).read_bytes()
    for (w,) in struct.iter_unpack("<I", d[:len(d) & ~3]):
        if w >> 16 in (0x1400, 0x1500) and w & 0xFFFF < 2048:
            extra.add(w & 0xFFFF)
X = "xyzw"
# Starts reached through jump tables, as reported by boot_probe ("starts left to the slow translation").
# A missing one costs speed, never correctness.
TABLE_STARTS = {"vu1_f030ec62cebd19e6": {0x11, 0x13, 0x2D, 0x2F, 0x34, 0x3D, 0x3F, 0x44, 0x48, 0x4C, 0x4F, 0x51, 0x94, 0x14B, 0x32B,
                                         0x15, 0x31, 0x41, 0x34E, 0x2eb}}

def s11(v):
    return (v & 0x7FF) - ((v & 0x400) << 1)


def fnv(b):
    h = 0xCBF29CE484222325
    for x in b:
        h = ((h ^ x) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


class Ins:
    """One instruction half: C++ text plus what it touches."""
    def __init__(s):
        s.rd, s.code, s.pre, s.vf, s.fields, s.kind = [], "", "", None, (), ""
        s.vir, s.viw, s.flags, s.target, s.cond, s.ilw = set(), None, False, None, None, False


def fields(dest):
    return [i for i in range(4) if dest & (8 >> i)]


def upper(w):
    o = Ins()
    fn, dest, ft, fs, fd = w & 63, fields(w >> 21 & 15), w >> 16 & 31, w >> 11 & 31, w >> 6 & 31
    bc = w & 3
    # Component "v" stands for all four at once.
    F = lambda r, i: f"vin(vl(s.vf[{r}]))" if i == "v" else f"vin(s.vf[{r}].f[{i}])"
    A = lambda i: "vl(s.acc)" if i == "v" else f"s.acc.f[{i}]"
    wide = lambda text: re.sub(r"\bs\.([qi])\b", r"_mm_set1_ps(s.\1)", text)

    def make(e, to, reads):
        o.rd = reads
        o.vf = None if to == "acc" else fd
        o.fields = dest
        old = "s.acc" if to == "acc" else f"s.vf[{fd}]"
        try:
            o.pre = f"V128 U=vsel<{sum(1 << i for i in dest)}>({old},vfix({wide(e('v'))}));"
        except TypeError:       # the outer product mixes components
            o.pre = f"V128 U={old};" + "".join(f"U.f[{i}]=vfix({e(i)});" for i in dest)
        o.code = "s.acc=U;" if to == "acc" else (f"s.vf[{fd}]=U;" if fd else "")
        o.flags = True
        o.mask = w >> 21 & 15
        return o
    S = lambda i: F(fs, i)
    TB = lambda i: f"_mm_set1_ps({F(ft, bc)})" if i == "v" else F(ft, bc)
    T = lambda i: F(ft, i)
    rs = [(fs, i) for i in dest]
    rb, rt = rs + [(ft, bc)], rs + [(ft, i) for i in dest]
    if fn < 0x3C:
        g = fn >> 2
        ops = {0: "+", 1: "-", 6: "*"}
        if g in ops: return make(lambda i: S(i) + ops[g] + TB(i), "vf", rb)
        if g == 2: return make(lambda i: f"{A(i)}+vfix({S(i)}*{TB(i)})", "vf", rb)
        if g == 3: return make(lambda i: f"{A(i)}-vfix({S(i)}*{TB(i)})", "vf", rb)
        if g in (4, 5) or fn in (0x1D, 0x1F, 0x2B, 0x2F):
            m = "fmax_" if g == 4 or fn in (0x1D, 0x2B) else "fmin_"
            y, r = (TB, rb) if g in (4, 5) else ((lambda i: "s.i"), rs) if fn in (0x1D, 0x1F) else (T, rt)
            make(lambda i: f"{m}({S(i)},{y(i)})", "vf", r)
            o.flags = False
            return o
        one = {0x1C: ("*", "q"), 0x1E: ("*", "i"), 0x20: ("+", "q"), 0x22: ("+", "i"), 0x24: ("-", "q"), 0x26: ("-", "i")}
        if fn in one: return make(lambda i: f"{S(i)}{one[fn][0]}s.{one[fn][1]}", "vf", rs)
        mad = {0x21: ("+", "q"), 0x23: ("+", "i"), 0x25: ("-", "q"), 0x27: ("-", "i")}
        if fn in mad: return make(lambda i: f"{A(i)}{mad[fn][0]}vfix({S(i)}*s.{mad[fn][1]})", "vf", rs)
        if fn == 0x28: return make(lambda i: f"{S(i)}+{T(i)}", "vf", rt)
        if fn == 0x29: return make(lambda i: f"{A(i)}+vfix({S(i)}*{T(i)})", "vf", rt)
        if fn == 0x2A: return make(lambda i: f"{S(i)}*{T(i)}", "vf", rt)
        if fn == 0x2C: return make(lambda i: f"{S(i)}-{T(i)}", "vf", rt)
        if fn == 0x2D: return make(lambda i: f"{A(i)}-vfix({S(i)}*{T(i)})", "vf", rt)
        if fn == 0x2E:
            return make(lambda i: f"{A(i)}-vfix({F(fs, (i + 1) % 3)}*{F(ft, (i + 2) % 3)})", "vf",
                        [(fs, i) for i in range(3)] + [(ft, i) for i in range(3)])
        raise ValueError(f"upper {w:08x}")
    x = (w >> 4 & 0x7C) | bc
    g = x >> 2
    if g == 0: return make(lambda i: f"{S(i)}+{TB(i)}", "acc", rb)
    if g == 1: return make(lambda i: f"{S(i)}-{TB(i)}", "acc", rb)
    if g == 2: return make(lambda i: f"{A(i)}+vfix({S(i)}*{TB(i)})", "acc", rb)
    if g == 3: return make(lambda i: f"{A(i)}-vfix({S(i)}*{TB(i)})", "acc", rb)
    if g == 6: return make(lambda i: f"{S(i)}*{TB(i)}", "acc", rb)
    if g in (4, 5) or x == 0x1D:
        k = float(1 << (0, 4, 12, 15)[bc])
        o.rd, o.vf, o.fields = rs, ft, dest
        e = (lambda i: f"U.f[{i}]=(float)(s32)s.vf[{fs}].u[{i}]/{k}f;") if g == 4 else \
            (lambda i: f"U.u[{i}]=cvtw({S(i)}*{k}f);") if g == 5 else \
            (lambda i: f"U.u[{i}]=s.vf[{fs}].u[{i}]&0x7fffffffu;")
        o.pre = f"V128 U=s.vf[{ft}];" + "".join(e(i) for i in dest)
        o.code = f"s.vf[{ft}]=U;" if ft else ""
        return o
    if x == 0x1F:
        o.rd = [(fs, 0), (fs, 1), (fs, 2), (ft, 3)]
        o.pre = f"u32 K=vu_clip(s.vf[{fs}],s.vf[{ft}].f[3]);"
        o.code = "vu_push_clip(s,c,K);"
        return o
    q = {0x1C: ("*", "q", 0), 0x1E: ("*", "i", 0), 0x20: ("+", "q", 0), 0x22: ("+", "i", 0), 0x24: ("-", "q", 0),
         0x26: ("-", "i", 0), 0x21: ("+", "q", 1), 0x23: ("+", "i", 1), 0x25: ("-", "q", 1), 0x27: ("-", "i", 1)}
    if x in q:
        op, r, m = q[x]
        return make(lambda i: f"{A(i)}{op}vfix({S(i)}*s.{r})" if m else f"{S(i)}{op}s.{r}", "acc", rs)
    if x == 0x28: return make(lambda i: f"{S(i)}+{T(i)}", "acc", rt)
    if x == 0x29: return make(lambda i: f"{A(i)}+vfix({S(i)}*{T(i)})", "acc", rt)
    if x == 0x2A: return make(lambda i: f"{S(i)}*{T(i)}", "acc", rt)
    if x == 0x2C: return make(lambda i: f"{S(i)}-{T(i)}", "acc", rt)
    if x == 0x2D: return make(lambda i: f"{A(i)}-vfix({S(i)}*{T(i)})", "acc", rt)
    if x == 0x2E:
        return make(lambda i: f"{F(fs, (i + 1) % 3)}*{F(ft, (i + 2) % 3)}", "acc",
                    [(fs, i) for i in range(3)] + [(ft, i) for i in range(3)])
    if x in (0x2F, 0x30): return o
    raise ValueError(f"upper special {x:02x} {w:08x}")


def lower(w, pc):
    o = Ins()
    if w == 0x8000033C or w == 0:
        return o
    op, dest = w >> 25, fields(w >> 21 & 15)
    t, f, dd, imm = w >> 16 & 31, w >> 11 & 31, w >> 6 & 31, s11(w)
    it, is_, id_ = t & 15, f & 15, dd & 15
    V = lambda r: f"s.vi[{r}]"

    def seti(r, e, reads=()):
        o.vir |= set(reads)
        if r:
            o.viw = r
            o.code += f"{V(r)}=({e})&0xffffu;"
        return o

    def load(a):
        o.vf, o.fields = t, dest
        o.code += f"{{const u8* M=vu_at(s,{a});" + (("".join(f"memcpy(&s.vf[{t}].u[{i}],M+{i * 4},4);" for i in dest)) if t else "") + "}"

    def store(a):
        o.rd = [(f, i) for i in dest]
        o.code += f"{{u8* M=vu_at(s,{a});" + "".join(f"memcpy(M+{i * 4},&s.vf[{f}].u[{i}],4);" for i in dest) + "}"
    if op == 0x00:
        o.vir = {is_}; load(f"{V(is_)}+{imm}"); return o
    if op == 0x01:
        o.vir = {it}; store(f"{V(it)}+{imm}"); return o
    if op in (0x04, 0x05) or (op == 0x40 and w & 63 >= 60 and (w >> 4 & 0x7C | w & 3) in (0x3E, 0x3F)):
        is_load = op == 0x04 or (op == 0x40 and w & 1 == 0)
        a = f"{V(is_)}+{imm if op != 0x40 else 0}"
        o.vir = {is_}
        if is_load:
            o.ilw = True
            return seti(it, f"vu_word(s,{a},{dest[0]})")
        o.vir.add(it)
        o.code = "".join(f"vu_set(s,{a},{i},{V(it)});" for i in dest)
        return o
    if op in (0x08, 0x09):
        k = (w & 0x7FF) | (w >> 10 & 0x7800)
        return seti(it, f"{V(is_)}{'+' if op == 8 else '-'}{k}u", [is_])
    im24 = w & 0xFFFFFF
    if op in (0x10, 0x11, 0x12, 0x13, 0x1C):
        o.kind = "flag"
        if op == 0x11: o.code = f"s.clip={im24:#x}u;"; return o
        e = {0x10: f"s.clip=={im24:#x}u", 0x12: f"(s.clip&{im24:#x}u)!=0", 0x13: f"(s.clip|{im24:#x}u)==0xffffffu", 0x1C: "s.clip&0xfffu"}[op]
        return seti(1 if op != 0x1C else it, e)
    im12 = (w & 0x7FF) | (w >> 10 & 0x800)
    if op in (0x14, 0x15, 0x16, 0x17):
        o.kind = "flag"
        if op == 0x15: o.code = f"s.status=(s.status&0x3fu)|{im12 & 0xFC0:#x}u;"; return o
        return seti(it, {0x14: f"(s.status&0xfffu)=={im12:#x}u", 0x16: f"s.status&{im12:#x}u", 0x17: f"(s.status&0xfffu)|{im12:#x}u"}[op])
    if op in (0x18, 0x1A, 0x1B):
        o.kind = "flag"
        return seti(it, {0x18: f"s.mac=={V(is_)}", 0x1A: f"s.mac&{V(is_)}", 0x1B: f"s.mac|{V(is_)}"}[op], [is_])
    if op in (0x20, 0x21, 0x28, 0x29, 0x2C, 0x2D, 0x2E, 0x2F):
        o.kind, o.target = "branch", (pc + 1 + imm) & 0x7FF
        B = lambda r: f"vu_branch_reg(s,{r})"
        S = lambda r: f"(s16){B(r)}"
        o.cond = {0x20: "true", 0x21: "true", 0x28: f"{B(it)}=={B(is_)}", 0x29: f"{B(it)}!={B(is_)}", 0x2C: f"{S(is_)}<0",
                  0x2D: f"{S(is_)}>0", 0x2E: f"{S(is_)}<=0", 0x2F: f"{S(is_)}>=0"}[op]
        o.vir = {is_, it} if op in (0x28, 0x29) else {is_} if op >= 0x2C else set()
        if op == 0x21: seti(it, f"{pc + 2}u")
        return o
    if op in (0x24, 0x25):
        o.kind, o.cond, o.vir = "jump", f"s.vi[{is_}]", {is_}
        if op == 0x25: seti(it, f"{pc + 2}u")
        return o
    if op == 0x40:
        fn = w & 63
        if fn == 0x30: return seti(id_, f"{V(is_)}+{V(it)}", [is_, it])
        if fn == 0x31: return seti(id_, f"{V(is_)}-{V(it)}", [is_, it])
        if fn == 0x32: return seti(it, f"{V(is_)}+{(dd & 31) - ((dd & 16) << 1)}", [is_])
        if fn == 0x34: return seti(id_, f"{V(is_)}&{V(it)}", [is_, it])
        if fn == 0x35: return seti(id_, f"{V(is_)}|{V(it)}", [is_, it])
        x, fsf, ftf = (w >> 4 & 0x7C) | (w & 3), w >> 21 & 3, w >> 23 & 3
        S, T = f"vin(s.vf[{f}].f[{fsf}])", f"vin(s.vf[{t}].f[{ftf}])"
        if x in (0x30, 0x31):
            o.rd, o.vf, o.fields = [(f, (i + (x & 1)) % 4) for i in dest], t, dest
            if t: o.code = f"{{V128 M=s.vf[{f}];" + "".join(f"s.vf[{t}].u[{i}]=M.u[{(i + (x & 1)) % 4}];" for i in dest) + "}"
            return o
        if x == 0x34: o.vir = {is_}; load(V(is_)); return seti(is_, f"{V(is_)}+1")
        if x == 0x36: seti(is_, f"{V(is_)}-1", [is_]); load(V(is_)); return o
        if x == 0x35: o.vir = {it}; store(V(it)); return seti(it, f"{V(it)}+1")
        if x == 0x37: seti(it, f"{V(it)}-1", [it]); store(V(it)); return o
        if x in (0x38, 0x39, 0x3A):
            o.kind = "div"
            o.rd = ([(f, fsf)] if x != 0x39 else []) + [(t, ftf)]
            e = {0x38: f"fdiv({S},{T})", 0x39: f"fsqrt({T})", 0x3A: f"fdiv({S},fsqrt({T}))"}[x]
            o.code = f"s.next_q={e};s.q_at=c+{13 if x == 0x3A else 7};"
            return o
        if x == 0x3B: o.kind = "waitq"; return o
        if x == 0x3C: o.rd = [(f, fsf)]; return seti(it, f"s.vf[{f}].u[{fsf}]")
        if x == 0x3D:
            o.vir, o.vf, o.fields = {is_}, t, dest
            if t: o.code = "".join(f"s.vf[{t}].u[{i}]=(u32)(s32)(s16){V(is_)};" for i in dest)
            return o
        if x in (0x68, 0x69): return seti(it, "s.top" if x == 0x68 else "s.itop")
        if x == 0x6C: o.kind, o.vir, o.code = "kick", {is_}, f"vu_xgkick(s,{V(is_)});"; return o
        if x == 0x64:
            o.vf, o.fields = t, dest
            o.kind = "readp"
            if t: o.code = "".join(f"s.vf[{t}].f[{i}]=s.p;" for i in dest)
            return o
        if x == 0x7B: o.kind = "waitp"; return o
        if 0x70 <= x <= 0x7E:
            P = lambda i: f"vin(s.vf[{f}].f[{i}])"
            sq = f"vfix({P(0)}*{P(0)}+{P(1)}*{P(1)}+{P(2)}*{P(2)})"
            e, lat, r = {0x70: (sq, 11, 3), 0x71: (f"fdiv(1.0f,{sq})", 18, 3), 0x72: (f"fsqrt({sq})", 18, 3),
                         0x73: (f"fdiv(1.0f,fsqrt({sq}))", 24, 3), 0x74: (f"std::atan2({P(1)},{P(0)})", 54, 3),
                         0x75: (f"std::atan2({P(2)},{P(0)})", 54, 3), 0x76: (f"vfix({P(0)}+{P(1)}+{P(2)}+{P(3)})", 12, 4),
                         0x78: (f"fsqrt({S})", 12, 0), 0x79: (f"fdiv(1.0f,fsqrt({S}))", 18, 0),
                         0x7A: (f"fdiv(1.0f,{S})", 12, 0), 0x7C: (f"std::sin({S})", 29, 0), 0x7D: (f"std::atan({S})", 54, 0),
                         0x7E: (f"std::exp(-{S})", 44, 0)}[x]
            o.kind = "efu"
            o.rd = [(f, i) for i in range(r)] if r else [(f, fsf)]
            o.code = f"s.next_p={e};s.p_at=c+{lat};"
            return o
    raise ValueError(f"lower {w:08x} at {pc:x}")


def translate(name, img, entries, full=None):
    n = len(img) // 8
    pairs = [struct.unpack_from("<II", img, i * 8) for i in range(n)]
    last = max((i for i, p in enumerate(pairs) if p != (0, 0)), default=0)
    first = 0
    ins, bad = {}, {}
    for i in range(last + 1):
        lo, up = pairs[i]
        try:
            u = upper(up & 0x07FFFFFF)
            if up >> 31:
                l = Ins(); l.imm = struct.unpack("<I", struct.pack("<I", lo))[0]
            else:
                l = lower(lo, i); l.imm = None
            ins[i] = (u, l, up >> 30 & 1)
        except (ValueError, KeyError, IndexError) as e:
            bad[i] = str(e)
    # reachable code from every known entry and every point where a program can resume
    seen, todo, labels = set(), sorted(e for e in entries if e in ins), set(e for e in entries if e in ins)
    returns = set()
    while todo:
        p = todo.pop()
        while p in ins and p not in seen:
            seen.add(p)
            u, l, end = ins[p]
            if l.kind in ("branch", "jump"):
                seen.add(p + 1) if p + 1 in ins else None
                if l.target is not None:
                    labels.add(l.target); todo.append(l.target)
                if l.viw: returns.add(p + 2); labels.add(p + 2); todo.append(p + 2)
                if l.kind == "jump" or l.cond == "true": break
                labels.add(p + 2); todo.append(p + 2)
                break
            if end:
                if p + 1 in ins: seen.add(p + 1)
                labels.add(p + 2); todo.append(p + 2)
                break
            p += 1
    reach_bad = {i: m for i, m in bad.items() if i - 1 in seen or i in labels}
    use_mac = any(ins[p][1].kind == "flag" and "s.mac" in ins[p][1].code for p in seen)
    use_status = any(ins[p][1].kind == "flag" and "s.status" in ins[p][1].code for p in seen)

    # Arithmetic flags are rarely read. A reader sees the flags of an instruction at least four cycles
    # older, so only the last four that set flags before it (on any path) can matter.
    follow = {}
    for p in seen:
        u, l, end = ins[p]
        before = ins.get(p - 1)
        nxt = {p + 1}
        if before and before[1].kind == "branch": nxt.add(before[1].target)
        if end or l.kind == "jump" or (before and (before[2] or before[1].kind == "jump")): nxt.add(None)
        follow[p] = nxt
    reads = {p for p in seen if ins[p][1].kind == "flag" and re.search(r"s\.(mac|status)", ins[p][1].code)}
    ahead, changed = {}, True   # how many earlier flag settings still matter, just before each instruction
    behind = {}
    while changed:
        changed = False
        for p in sorted(seen, reverse=True):
            after = max(4 if q is None or q not in seen else ahead.get(q, 0) for q in follow[p])
            here = max(after - 1, 0) if ins[p][0].flags else after
            if p in reads: here = 4
            behind[p] = after
            if ahead.get(p, 0) != here: ahead[p] = here; changed = True
    sticky = any("0xfc0" in ins[p][1].code or ins[p][1].kind == "flag" and "s.status" in ins[p][1].code for p in seen)
    needed = {p for p in seen if ins[p][0].flags and (sticky or behind[p] > 0)}

    # A result is ready four cycles later. The delay needs tracking only between instructions that can run
    # less than four steps apart; places reached through tables count as "anything may have just happened".
    everything = {(r, i) for r in range(33) for i in range(4)} | {("i", r) for r in range(16)}
    writes, uses = {}, {}
    for p in seen:
        u, l, _ = ins[p]
        writes[p] = {(h.vf, i) for h in (u, l) if h.vf for i in h.fields} | ({("i", l.viw)} if l.ilw and l.viw else set())
        uses[p] = {tuple(r) for r in u.rd + l.rd if r[0]} | {("i", r) for r in l.vir if r}
    back = {p: set() for p in seen}
    for p in seen:
        for q in follow[p]:
            if q in back: back[q].add(p)

    def near(edges, sets, open_ends):
        ring = [{p: set() for p in seen} for _ in range(4)]
        for step in range(1, 4):
            for p in seen:
                got = set(everything) if p in open_ends else set()
                for q in edges[p]:
                    if q in seen: got |= sets[q] if step == 1 else ring[step - 1][q]
                    else: got = set(everything)
                ring[step][p] = got
        return {p: ring[1][p] | ring[2][p] | ring[3][p] for p in seen}
    recent = near(back, writes, {e for e in entries if e in seen})
    soon = near(follow, uses, set())

    def body(p):
        u, l, _ = ins[p]
        t = []
        rd = sorted(set(r for r in u.rd + l.rd if r[0] and tuple(r) in recent[p]))
        waits = sorted(r for r in l.vir - {0} if ("i", r) in recent[p])
        if rd: t.append("vu_wait(c," + ",".join(f"s.ready[{r}][{i}]" for r, i in rd) + ");")
        if waits: t.append("vu_wait(c," + ",".join(f"R[{r}]" for r in waits) + ");")
        if l.kind in ("div", "waitq"): t.append("if(s.q_at>c)c=s.q_at;")
        if l.kind in ("efu", "waitp"): t.append("if(s.p_at>c)c=s.p_at;")
        if "s.q" in u.pre or l.kind == "div": t.append("vu_q(s,c);")
        if l.kind in ("readp", "efu"): t.append("vu_p(s,c);")
        if l.kind == "flag": t.append("vu_flags(s,c);" + ("vu_mac(s,c);" if not sticky and "s.mac" in l.code else ""))
        if l.imm is not None: t.append(f"s.i=vu_bits({l.imm:#x}u);")
        t.append(u.pre)
        nxt = ins.get(p + 1)
        if l.viw and not l.ilw and l.kind != "flag" and nxt and nxt[1].kind in ("branch", "jump") and l.viw in nxt[1].vir:
            t.append(f"s.vi_old=s.vi[{l.viw}];s.vi_old_reg={l.viw};")
        if l.kind not in ("branch", "jump"):
            # when both halves write the same register the upper one wins
            if l.vf is not None and l.vf == u.vf and l.vf:
                t.append(f"{{V128 keep=s.vf[{l.vf}];{l.code}s.vf[{l.vf}]=keep;}}")
            else:
                t.append(l.code)
        t.append(u.code)
        if u.flags and (use_mac or use_status) and p in needed: t.append(f"vu_push_mac(s,c,U,{u.mask});" if sticky else f"vu_keep_mac(s,c,U,{u.mask});")
        for h in (u, l):
            if h.vf: t.append("".join(f"s.ready[{h.vf}][{i}]=c+4;" for i in h.fields if (h.vf, i) in soon[p]))
        if l.ilw and l.viw and ("i", l.viw) in soon[p]: t.append(f"R[{l.viw}]=c+4;")
        t.append("c++;")
        return "{" + "".join(t) + "}"
    # The fast version only starts at places known to be used, which lets the compiler combine instructions.
    # Anywhere else it hands over, in mid-program, to the full version, where every instruction is a start.
    head = "u32 c=0;u32 R[16]{};vu_begin(s);" if full else "u32 c=0;u32 R[16]{};if(s.handed){c=s.kept_c;memcpy(R,s.kept_r,64);s.handed=false;}else vu_begin(s);"
    o = [f"static void {name}(VuState& s,u32 entry){{", head, "again:switch(entry){"]
    live = sorted(x for x in labels if x in seen)
    o += [f"case {x}:goto L{x};" for x in live]
    if full: o.append(f"default:s.kept_c=c;memcpy(s.kept_r,R,64);s.handed=true;vu_note_start(entry);return {full}(s,entry);}}")
    else: o.append("default:s.resume=entry;rt_stop(\"vertex program jumped to unknown code\",entry,0);}")
    order, prev = sorted(seen), None
    done = set()
    for p in order:
        if p in done and p not in labels:
            continue
        if p in done or (prev is not None and prev is not False and prev + 1 != p):
            pass
        u, l, end = ins[p]
        if p in labels: o.append(f"L{p}:;")
        fall = True
        if l.kind in ("branch", "jump"):
            delay = body(p + 1) if p + 1 in ins else ""
            cond = l.cond
            o.append(f"{{bool taken=true;u32 to=0;(void)to;if(c>4000000u)vu_stuck(s,{p});")
            if l.target == p:       # waits for a signal from the main program: hand control back until then
                o.append(f"if({cond}){{s.waiting=true;s.resume={p};return;}}s.waiting=false;")
            rw = [r for r in sorted(l.vir - {0}) if ("i", r) in recent[p]]
            if rw: o.append("vu_wait(c," + ",".join(f"R[{r}]" for r in rw) + ");")
            o.append(f"to={cond};" if l.kind == "jump" else f"taken={cond};")
            o.append("s.vi_old_reg=0;")
            o.append(body(p))
            if l.viw: o.append(l.code)
            o.append(delay)
            if ins.get(p + 1, (0, 0, 0))[2] or end:
                o.append(f"if(taken){{s.resume={'to' if l.kind == 'jump' else l.target};return vu_end(s,c);}}s.resume={p + 2};return vu_end(s,c);}}")
            elif l.kind == "jump": o.append("entry=to;goto again;}")
            else: o.append(f"if(taken)goto L{l.target};}}" if l.target in live else f"if(taken){{entry={l.target};goto again;}}}}")
            if p + 2 in live: o.append(f"goto L{p + 2};")
            done.add(p + 1)
        elif end:
            o.append(body(p))
            if p + 1 in ins: o.append(body(p + 1))
            o.append(f"s.resume={p + 2};return vu_end(s,c);")
            done.add(p + 1)
        else:
            o.append(body(p))
            if p + 1 not in seen: o.append(f"entry={p + 1};goto again;")
            elif p + 1 in done or p + 1 in live: o.append(f"goto L{p + 1};" if p + 1 in live else f"entry={p + 1};goto again;")
    o.append("}")
    # A delay slot reached both ways was skipped above unless it is a label; labels are always emitted.
    print(f"{name}: {len(seen)} instructions, {len(live)} starts, flags mac={use_mac} status={use_status} set by {len(needed)} of {sum(ins[p][0].flags for p in seen)}, "
          f"undecodable reached {reach_bad}")
    return "\n".join(o), first, last + 1


text = ['#include "frontend.h"', '#include "runtime.h"', '#include "vu_support.h"']
table = []
done = {}
for b in sorted(src.glob("vu*.bin")):
    img = b.read_bytes()
    unit = int(b.name[2])
    ent = {int(x, 16) for x in b.with_suffix(".txt").read_text().split()}
    ent |= {e for e in extra if e < len(img) // 8} if unit == 1 else set()
    # Programs also jump through tables held in data, so any instruction can be a start.
    name = "program_" + re.sub(r"\W", "_", b.stem)
    code, first, count = translate(name + "_full", img, ent | set(range(len(img) // 8)))
    text.append(code)
    code, first, count = translate(name, img, ent | TABLE_STARTS.get(b.stem, set()), name + "_full")
    text.append(code)
    table.append(f"{{{fnv(img[first * 8:(first + count) * 8]):#x}ull,{first},{count},{name}}},")
text.append("const VuEntry g_vu_programs[]={" + "".join(table) + "{0,0,0,nullptr}};")
text.append(f"const u32 g_vu_program_count={len(table)};")
out.write_text("\n".join(text) + "\n")
print("entry points from the executable:", sorted(hex(x) for x in extra))
