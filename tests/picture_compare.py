"""Average difference (0-255) between two pictures saved by boot_probe. Usage: python -I picture_compare.py a.png b.png [...]"""
import struct
import sys
import zlib


def load(path):
    b = open(path, "rb").read()
    w, h = struct.unpack(">II", b[16:24])
    at, z = 33, b""
    while at < len(b):
        n, = struct.unpack(">I", b[at:at + 4])
        if b[at + 4:at + 8] == b"IDAT":
            z += b[at + 8:at + 8 + n]
        at += 12 + n
    return w, h, zlib.decompress(z)


for a, b in zip(sys.argv[1::2], sys.argv[2::2]):
    (w, h, x), (w2, h2, y) = load(a), load(b)
    if (w, h) != (w2, h2):
        print("999")
        continue
    total = count = 0
    for row in range(0, h, 2):
        at = row * (w * 3 + 1) + 1
        for i in range(at, at + w * 3, 10):
            total += abs(x[i] - y[i])
            count += 1
    print(f"{total / count:.3f}")