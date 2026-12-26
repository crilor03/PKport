"""Extract the ISO9660 filesystem from a raw MODE2/2352 PS2 CD image.

Usage: python -I extract_disc.py <game.bin> <output_dir> <manifest.json>
The source image is only ever opened for reading.
"""
import hashlib
import json
import mmap
import struct
import sys
from pathlib import Path

RAW = 2352
HDR = 24      # sync(12) + header(4) + subheader(8)
USER = 2048   # Mode 2 Form 1 payload


class Disc:
    def __init__(self, path):
        self.f = open(path, "rb")
        self.m = mmap.mmap(self.f.fileno(), 0, access=mmap.ACCESS_READ)
        self.sectors = len(self.m) // RAW

    def read(self, lba, size):
        n = (size + USER - 1) // USER
        if lba < 0 or lba + n > self.sectors:
            raise ValueError(f"extent out of range: lba={lba} size={size}")
        out = bytearray()
        for i in range(lba, lba + n):
            p = i * RAW + HDR
            out += self.m[p:p + USER]
        return bytes(out[:size])

    def form2_count(self, lba, size):
        n = (size + USER - 1) // USER
        return sum(1 for i in range(lba, lba + n) if self.m[i * RAW + 18] & 0x20)


def walk(disc, lba, size, prefix, seen):
    if lba in seen:
        return
    seen.add(lba)
    data = disc.read(lba, size)
    pos = 0
    while pos < len(data):
        n = data[pos]
        if n == 0:
            pos = (pos // USER + 1) * USER
            continue
        rec = data[pos:pos + n]
        pos += n
        ext, = struct.unpack_from("<I", rec, 2)
        length, = struct.unpack_from("<I", rec, 10)
        flags = rec[25]
        name = rec[33:33 + rec[32]]
        if name in (b"\0", b"\1"):
            continue
        text = name.decode("ascii", "replace").split(";")[0].rstrip(".")
        if not text or text in (".", "..") or any(c in text for c in '/\\:*?"<>|'):
            raise ValueError(f"unsafe name on disc: {name!r}")
        rel = prefix + (text,)
        if flags & 2:
            yield from walk(disc, ext, length, rel, seen)
        else:
            yield rel, ext, length


def main():
    src, out, manifest = map(Path, sys.argv[1:4])
    disc = Disc(src)
    pvd = disc.read(16, USER)
    if pvd[1:6] != b"CD001":
        raise SystemExit("no ISO9660 volume descriptor at sector 16")
    info = {
        "volume_id": pvd[40:72].decode("ascii", "replace").strip(),
        "system_id": pvd[8:40].decode("ascii", "replace").strip(),
        "created": pvd[813:829].decode("ascii", "replace"),
        "volume_sectors": struct.unpack_from("<I", pvd, 80)[0],
        "image_sectors": disc.sectors,
        "files": [],
    }
    root = pvd[156:190]
    lba, = struct.unpack_from("<I", root, 2)
    size, = struct.unpack_from("<I", root, 10)
    for rel, ext, length in walk(disc, lba, size, (), set()):
        data = disc.read(ext, length)
        dst = out.joinpath(*rel)
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(data)
        info["files"].append({
            "path": "/".join(rel), "lba": ext, "size": length,
            "form2_sectors": disc.form2_count(ext, length),
            "sha256": hashlib.sha256(data).hexdigest(),
            "head": data[:16].hex(),
        })
    manifest.parent.mkdir(parents=True, exist_ok=True)
    manifest.write_text(json.dumps(info, indent=1), encoding="utf-8")
    print({k: v for k, v in info.items() if k != "files"})
    print("files:", len(info["files"]), "bytes:", sum(f["size"] for f in info["files"]))
    for f in sorted(info["files"], key=lambda f: -f["size"])[:70]:
        print(f'{f["size"]:>11} {f["lba"]:>7} f2={f["form2_sectors"]:<6} {f["head"]} {f["path"]}')


if __name__ == "__main__":
    main()
