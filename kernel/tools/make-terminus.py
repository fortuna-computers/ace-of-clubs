#!/usr/bin/env python3
"""Writes terminus-6x12.fvf and terminus-10x20.fvf in programs/fonts.

Run by hand on a Debian PC when the fonts should change (the .fvf files are committed;
no build runs this). The glyphs are those of every Terminus console font of
console-setup-linux: each of its PSF files has at most 512 glyphs, together they cover
far more of Unicode. The format: doc/developer/formats.md, "FVF fonts".
"""
import glob
import gzip
import os
import struct
import sys

CONSOLEFONTS = "/usr/share/consolefonts"
COLUMNS = 32          # characters per sheet row
MAX_RANGES = 255      # the header holds the count in one byte


def read_psf(path):
    """(width, height, {code point: glyph rows as bytes}) of a PSF1 or PSF2 file."""
    with gzip.open(path) as f:
        data = f.read()
    if data[:2] == b"\x36\x04":
        mode, height = data[2], data[3]
        width, size, start = 8, height, 4
        count = 512 if mode & 1 else 256
        table = data[start + count * size:]
        entries, chars, in_sequence = [], [], False
        for (u,) in struct.iter_unpack("<H", table):
            if u == 0xFFFF:
                entries.append(chars)
                chars, in_sequence = [], False
            elif u == 0xFFFE:
                in_sequence = True      # combining sequences: not drawable by the card
            elif not in_sequence:
                chars.append(u)
    elif data[:4] == b"\x72\xb5\x4a\x86":
        _, start, _, count, size, height, width = struct.unpack_from("<7I", data, 4)
        table = data[start + count * size:]
        entries = [[ord(c) for c in e.split(b"\xfe")[0].decode("utf-8")]
                   for e in table.split(b"\xff")[:count]]
    else:
        sys.exit(f"{path}: not a PSF file")
    if len(entries) != count:
        sys.exit(f"{path}: {count} glyphs but {len(entries)} entries in its Unicode table")
    glyphs = {}
    for i, chars in enumerate(entries):
        rows = data[start + i * size:start + (i + 1) * size]
        for u in chars:
            glyphs[u] = rows
    return width, height, glyphs


def merge(psf_size, width, height):
    paths = sorted(glob.glob(f"{CONSOLEFONTS}/*-Terminus{psf_size}.psf.gz"),
                   key=lambda p: (not os.path.basename(p).startswith("Uni3-"), p))
    if not paths:
        sys.exit(f"no Terminus {psf_size} in {CONSOLEFONTS} (package console-setup-linux)")
    merged = {}
    for path in paths:
        w, h, glyphs = read_psf(path)
        if (w, h) != (width, height):
            sys.exit(f"{path}: {w}x{h}, expected {width}x{height}")
        for u, rows in glyphs.items():
            if u >= 0x20:
                merged.setdefault(u, rows)     # Uni3 wins
    return merged


def fvf(width, height, glyphs):
    ranges = []                                # [first, count]
    for u in sorted(glyphs):
        if ranges and u == ranges[-1][0] + ranges[-1][1]:
            ranges[-1][1] += 1
        else:
            ranges.append([u, 1])
    if len(ranges) > MAX_RANGES:
        sys.exit(f"{len(ranges)} ranges, the format holds {MAX_RANGES}")
    out = bytearray(struct.pack("<2sBBBBHBI", b"FF", 1, 0, width, height, COLUMNS,
                                len(ranges), ord("?")))
    for first, count in ranges:
        out += struct.pack("<IH", first, count)
    # The sheet: COLUMNS cells side by side, each pixel row of it starting on a new byte.
    chars = sorted(glyphs)
    glyph_row = (width + 7) // 8
    stride = (COLUMNS * width + 7) // 8
    for i in range(0, len(chars), COLUMNS):
        for y in range(height):
            bits = 0
            for u in chars[i:i + COLUMNS]:
                row = glyphs[u][y * glyph_row:(y + 1) * glyph_row]
                bits = bits << width | int.from_bytes(row, "big") >> (glyph_row * 8 - width)
            used = len(chars[i:i + COLUMNS]) * width
            out += (bits << (stride * 8 - used)).to_bytes(stride, "big")
    return bytes(out), len(chars), len(ranges)


def main():
    fonts = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "programs", "fonts")
    for name, psf_size, width, height in (("terminus-6x12", "12x6", 6, 12),
                                          ("terminus-10x20", "20x10", 10, 20)):
        data, chars, ranges = fvf(width, height, merge(psf_size, width, height))
        with open(os.path.join(fonts, name + ".fvf"), "wb") as f:
            f.write(data)
        print(f"{name}.fvf: {chars} characters in {ranges} ranges, {len(data)} bytes")


if __name__ == "__main__":
    main()
