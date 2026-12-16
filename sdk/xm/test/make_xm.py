#!/usr/bin/env python3
"""Writes the XM fixtures of sdk/xm's host tests (16.39c). Standard library only.
Run once by hand in this folder; the outputs are checked in (tone.xm is also
copied to programs/tests/ for audio.t, 16.39d)."""
import math
import struct

CHANNELS = 2
# A looped 64-byte sine, signed 8-bit; stored delta-coded in the file.
SINE = [int(100 * math.sin(2 * math.pi * i / 64)) for i in range(64)]


def delta(samples):
    out, prev = bytearray(), 0
    for s in samples:
        out.append((s - prev) & 0xFF)
        prev = s
    return bytes(out)


def slot(note=0, inst=0, vol=0, effect=0, param=0):
    return bytes([note, inst, vol, effect, param])


def pattern(rows, slots):
    """slots: {(row, channel): slot bytes}; unpacked, five bytes a slot."""
    data = b"".join(slots.get((r, c), slot()) for r in range(rows) for c in range(CHANNELS))
    return struct.pack("<IBHH", 9, 0, rows, len(data)) + data


def instrument():
    head = struct.pack("<I22sBH", 263, b"sine", 0, 1)
    head += struct.pack("<I", 40) + bytes(96) + bytes(48) + bytes(48)
    head += bytes([0, 0, 0, 0, 0, 0, 0, 0])      # point counts, sustain/loop points
    head += bytes([0, 0, 0, 0, 0, 0])            # env types, vibrato type/sweep/depth/rate
    head += struct.pack("<H", 0) + bytes(22)     # fadeout, reserved
    sample = struct.pack("<IIIBbBBbB22s", len(SINE), 0, len(SINE), 64, 0, 1, 128, 0, 0, b"sine")
    return head + sample + delta(SINE)


def make(name, patterns, orders, speed=6, bpm=125):
    out = b"Extended Module: " + name.encode().ljust(20) + b"\x1a" + b"tester".ljust(20)
    out += struct.pack("<HIHHHHHHHH", 0x0104, 276, len(orders), 0, CHANNELS, len(patterns), 1, 1, speed, bpm)
    out += bytes(orders).ljust(256, b"\0")
    return out + b"".join(patterns) + instrument()


C4 = 49
tone = make("tone test", [pattern(16, {(0, 0): slot(C4, 1)})], [0])
# Pattern 1 jumps back to order 0 (Bxx) after its row 3: 8 + 4 rows.
jump = make("jump test", [pattern(8, {(0, 0): slot(C4, 1)}), pattern(8, {(3, 1): slot(effect=0xB, param=0)})], [0, 1])
files = {"tone.xm": tone, "jump.xm": jump, "trunc.xm": tone[:len(tone) - 40]}
for fname, data in files.items():
    with open(fname, "wb") as f:
        f.write(data)
