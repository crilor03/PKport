"""Locate library boundaries: syscall wrappers, their callers, and string users.

Usage: python -I xref.py <elf> <survey.json> <out.txt> [string-regex]
"""
import bisect
import collections
import json
import re
import struct
import sys

d = open(sys.argv[1], "rb").read()
_, OFF, BASE, _, SIZE, _, _, _ = struct.unpack_from("<8I", d, struct.unpack_from("<I", d, 28)[0])
W = struct.unpack_from(f"<{SIZE // 4}I", d, OFF)
sv = json.load(open(sys.argv[2]))
F = sv["functions"]
hi = max(b for _, b in sv["code_runs"])


def fn(a):
    return F[bisect.bisect_right(F, a) - 1]


callers, users, regs, wrap = collections.defaultdict(set), collections.defaultdict(set), {}, {}
for i, w in enumerate(W[:(hi - BASE) // 4 + 1]):
    pc = BASE + i * 4
    op, rs, rt = w >> 26, (w >> 21) & 31, (w >> 16) & 31
    if op == 3:
        callers[(w & 0x3FFFFFF) << 2].add(fn(pc))
    if w == 12 and W[i - 1] >> 16 == 0x2403:
        n = W[i - 1] & 0xFFFF
        wrap[pc - 4] = n - 0x10000 if n & 0x8000 else n
    if op == 15:
        regs[rt] = (w & 0xFFFF) << 16
    elif op == 9 and rs in regs:
        im = w & 0xFFFF
        users[(regs[rs] + (im - 0x10000 if im & 0x8000 else im)) & 0xFFFFFFFF].add(fn(pc))
out = ["SYSCALL WRAPPERS"]
for a, n in sorted(wrap.items(), key=lambda x: x[1]):
    out.append(f"{n:5} {a:#x} callers: " + " ".join(hex(c) for c in sorted(callers[a])[:14]))
out.append("\nSTRINGS AND THEIR USERS")
rx = re.compile(sys.argv[4] if len(sys.argv) > 4 else ".")
for m in re.finditer(rb"[\x20-\x7e\n\t]{4,}", d[OFF + hi - BASE:OFF + SIZE]):
    a = hi + m.start()
    t = m.group().decode("latin1").replace("\n", "\\n")
    if a in users and rx.search(t):
        out.append(f"{a:#x} {t[:110]!r} <- " + " ".join(hex(c) for c in sorted(users[a])[:6]))
open(sys.argv[3], "w").write("\n".join(out))
print("wrappers", len(wrap), "strings with users", len(out) - len(wrap) - 2)
