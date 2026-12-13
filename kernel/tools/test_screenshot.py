#!/usr/bin/env python3
"""Host tests for screenshot.py (task 12.3b): FVB decoding (raw and RLE),
the PNG it writes, the base64 block's extraction, and the terminal
mirror's decoding. Run by `make test`."""

import base64
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import screenshot as shot  # noqa: E402


def fvb(width, height, fmt, body, transparent=255):
    return b"FB" + struct.pack("<BHHBB", 1, width, height, transparent, fmt) + body


# A 3x2 picture: odd width, so raw rows are padded to a whole byte.
PIXELS = bytes([1, 2, 15, 0, 0, 8])
RAW = fvb(3, 2, 0, bytes([0x12, 0xF0, 0x00, 0x80]))
RLE = fvb(3, 2, 1, bytes([0x01, 0x02, 0x0F, 0x10, 0x08]))


def read_png(data):
    """(width, height, palette, pixels) of an 8-bit palette PNG."""
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    at, chunks = 8, {}
    while at < len(data):
        (n,) = struct.unpack_from(">I", data, at)
        kind, body = data[at + 4:at + 8], data[at + 8:at + 8 + n]
        (crc,) = struct.unpack_from(">I", data, at + 8 + n)
        assert crc == zlib.crc32(kind + body), kind
        chunks[kind] = chunks.get(kind, b"") + body
        at += 12 + n
    assert b"IEND" in chunks
    width, height, depth, color, _, _, _ = struct.unpack(">IIBBBBB", chunks[b"IHDR"])
    assert (depth, color) == (8, 3)
    raw = zlib.decompress(chunks[b"IDAT"])
    rows = [raw[y * (width + 1):(y + 1) * (width + 1)] for y in range(height)]
    assert all(r[0] == 0 for r in rows)   # filter "none"
    pal = chunks[b"PLTE"]
    palette = [tuple(pal[i:i + 3]) for i in range(0, len(pal), 3)]
    return width, height, palette, b"".join(r[1:] for r in rows)


def test_decode():
    assert shot.decode_fvb(RAW) == (3, 2, PIXELS)
    assert shot.decode_fvb(RLE) == (3, 2, PIXELS)
    long_run = fvb(20, 1, 1, bytes([0xF5, 0x35]))   # 16 + 4 pixels of color 5
    assert shot.decode_fvb(long_run) == (20, 1, bytes([5]) * 20)
    for bad in (b"XB" + RAW[2:], RAW[:-1], RLE[:-1], RLE + b"\x00",
                fvb(3, 1, 1, bytes([0x21, 0x01])),   # a run past the row's end
                fvb(3, 2, 2, b""), b"FB\x02" + RAW[3:]):
        try:
            shot.decode_fvb(bad)
        except ValueError:
            continue
        raise AssertionError(f"accepted {bad!r}")


def test_png():
    width, height, palette, pixels = read_png(shot.encode_png(3, 2, PIXELS))
    assert (width, height, pixels) == (3, 2, PIXELS)
    assert palette == shot.PALETTE and len(palette) == 16
    assert palette[15] == (250, 250, 250) and palette[14] == (255, 234, 64)


def test_extract():
    data = bytes(range(256)) * 3
    lines = base64.b64encode(data).decode()
    lines = "\r\n".join(lines[i:i + 76] for i in range(0, len(lines), 76))
    text = ("$ screenshot\r\nsome noise\r\n" + shot.BEGIN + "\r\n" + lines + "\r\n"
            + shot.END + "\r\n$ \x1b[K")
    assert shot.extract_base64(text) == data
    old = shot.BEGIN + "\nAAAA\n" + shot.END + "\n"
    assert shot.extract_base64(old + text) == data   # the last block wins
    for bad in ("no markers here", shot.BEGIN + "\n@@@@\n" + shot.END, shot.END + shot.BEGIN):
        try:
            shot.extract_base64(bad)
        except ValueError:
            continue
        raise AssertionError(f"accepted {bad!r}")


def test_mirror():
    # Debug log lines as tty.c's mirror writes them: colors, other lines in
    # between, a long output line split in two, input and other terminals.
    log = ('\x1b[0;32mI (100) tty: tty0 < "screenshot\\r"\x1b[0m\n'
           'I (101) tty: tty0 > "-----BEGIN FVB-----\\r\\n"\n'
           'I (102) proc: 7 screenshot started by 2, group 7\n'
           'I (103) tty: tty0 > "QUJD"\n'
           'I (104) tty: tty0 > "REVG\\r\\n"\n'
           'I (105) tty: tty1 > "not this terminal\\r\\n"\n')
    assert shot.mirror_text(log) == "-----BEGIN FVB-----\r\nQUJDREVG\r\n"
    assert shot.unescape(r'a\tb\x1b[K\"\\x41') == 'a\tb\x1b[K"\\x41'


if __name__ == "__main__":
    test_decode()
    test_png()
    test_extract()
    test_mirror()
    print("test_screenshot: all passed")
