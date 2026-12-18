#!/usr/bin/env python3
"""Make interlaced.png (16.50c): a 40x30 RGB gradient, Adam7, filter 0 (Pillow cannot write interlaced PNG)."""
import struct, sys, zlib

W, H = 40, 30
def px(x, y):
    return (x * 255 // W, y * 255 // H, 128)

passes = [(0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4), (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2)]
raw = b""
for x0, y0, dx, dy in passes:
    for y in range(y0, H, dy):
        xs = list(range(x0, W, dx))
        if xs:
            raw += b"\0" + b"".join(bytes(px(x, y)) for x in xs)

def chunk(t, d):
    c = struct.pack(">I", len(d)) + t + d
    return c + struct.pack(">I", zlib.crc32(t + d))

out = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 1)) \
    + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")
open(sys.argv[1] if len(sys.argv) > 1 else "interlaced.png", "wb").write(out)
