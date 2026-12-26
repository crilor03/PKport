"""Summarise a PS2 ELF: headers, sections, symbols, code statistics, strings.

Usage: python -I elf_report.py <elf> <out_dir>
"""
import collections
import json
import re
import struct
import sys
from pathlib import Path


def cstr(b, o):
    return b[o:b.index(b"\0", o)].decode("latin1")


def main():
    path, out = Path(sys.argv[1]), Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    d = path.read_bytes()
    (typ, mach, _ver, entry, phoff, shoff, flags, _eh, phes, phn, shes, shn, shstr) = \
        struct.unpack_from("<HHIIIIIHHHHHH", d, 16)
    print(f"type={typ} machine={mach} entry={entry:#x} flags={flags:#x} ph={phn} sh={shn}")
    segs = [struct.unpack_from("<8I", d, phoff + i * phes) for i in range(phn)]
    for s in segs:
        print("PH type=%d off=%#x vaddr=%#x filesz=%#x memsz=%#x flags=%#x align=%#x"
              % (s[0], s[1], s[2], s[4], s[5], s[6], s[7]))
    secs = [struct.unpack_from("<10I", d, shoff + i * shes) for i in range(shn)]
    names = []
    for s in secs:
        names.append(cstr(d, secs[shstr][4] + s[0]) if shn else "")
    for n, s in zip(names, secs):
        print(f"SH {n:<20} type={s[1]:#x} addr={s[3]:#x} off={s[4]:#x} size={s[5]:#x}")
    syms = []
    for s in secs:
        if s[1] == 2:
            stro = secs[s[6]][4]
            for o in range(s[4], s[4] + s[5], 16):
                n, v, z, info, _o, ndx = struct.unpack_from("<IIIBBH", d, o)
                syms.append((v, z, info & 15, ndx, cstr(d, stro + n)))
    print("symbols:", len(syms), "functions:", sum(1 for s in syms if s[2] == 2))
    (out / "symbols.txt").write_text(
        "\n".join(f"{v:08x} {z:6x} {t} {x:4x} {n}" for v, z, t, x, n in sorted(syms)), encoding="utf-8")

    text = next((s for n, s in zip(names, secs) if n == ".text"), None)
    lo, off, size = (text[3], text[4], text[5]) if text else (segs[0][2], segs[0][1], segs[0][4])
    ops, targets, sysc, jr_other = collections.Counter(), collections.Counter(), collections.Counter(), 0
    words = struct.unpack_from(f"<{size // 4}I", d, off)
    for i, w in enumerate(words):
        op = w >> 26
        if op == 3:
            t = (w & 0x3FFFFFF) << 2
            if lo <= t < lo + size:
                targets[t] += 1
        elif op == 0x1C:
            ops["MMI"] += 1
        elif op == 0x12:
            ops["COP2/VU0 macro"] += 1
        elif op == 0x11:
            ops["COP1/FPU"] += 1
        elif op in (0x36, 0x3E):
            ops["LQC2/SQC2"] += 1
        elif op in (0x1E, 0x1F):
            ops["LQ/SQ"] += 1
        elif op == 0 and w & 0x3F == 9:
            ops["JALR (indirect call)"] += 1
        elif op == 0 and w & 0x3F == 8 and (w >> 21) & 31 != 31:
            jr_other += 1
        elif w == 0x0000000C and i:
            p = words[i - 1]
            if p >> 16 == 0x2403:
                sysc[struct.unpack("<h", struct.pack("<H", p & 0xFFFF))[0]] += 1
    print("text words:", len(words), dict(ops), "JR non-ra:", jr_other)
    print("distinct direct call targets:", len(targets))
    print("syscalls:", dict(sorted(sysc.items())))
    strings = [(m.start(), m.group().decode("latin1")) for m in re.finditer(rb"[\x20-\x7e]{5,}", d)]
    (out / "strings.txt").write_text("\n".join(f"{o:08x} {s}" for o, s in strings), encoding="utf-8")
    print("strings:", len(strings))
    (out / "call_targets.json").write_text(json.dumps({hex(k): v for k, v in targets.most_common()}))


if __name__ == "__main__":
    main()
