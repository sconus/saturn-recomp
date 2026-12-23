#!/usr/bin/env python3
"""Changes one dot of a PNG written by runtime/png.c (8-bit RGB, filter 0).
Used by scripts/breaks.sh to prove that a reference picture is compared.

    python3 -I scripts/png-poke.py FILE X Y RRGGBB
"""
import struct, sys, zlib

path, x, y, rgb = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), bytes.fromhex(sys.argv[4])
d = open(path, "rb").read()
i, chunks = 8, []
while i < len(d):
    n, = struct.unpack(">I", d[i:i + 4])
    chunks.append((d[i + 4:i + 8], d[i + 8:i + 8 + n]))
    i += 12 + n
w, h, depth, ctype = struct.unpack(">IIBB", chunks[0][1][:10])
assert chunks[0][0] == b"IHDR" and depth == 8 and ctype == 2, "only 8-bit RGB"
raw = bytearray(zlib.decompress(b"".join(c for t, c in chunks if t == b"IDAT")))
stride = 1 + 3 * w
assert all(raw[r * stride] == 0 for r in range(h)), "only filter 0"
at = y * stride + 1 + 3 * x
raw[at:at + 3] = rgb
def chunk(t, c): return struct.pack(">I", len(c)) + t + c + struct.pack(">I", zlib.crc32(t + c))
out = d[:8] + chunk(b"IHDR", chunks[0][1]) + chunk(b"IDAT", zlib.compress(bytes(raw))) + chunk(b"IEND", b"")
open(path, "wb").write(out)
