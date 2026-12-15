#!/usr/bin/env python3
"""Writes the MOD fixtures of sdk/mod's host tests (11.12a). Standard library only.
Run once by hand in this folder; the outputs are checked in (tone.mod is also
copied to programs/tests/ for audio.t)."""
import struct

SAMPLE = bytes([100] * 16 + [156] * 16)     # a 32-byte square wave (signed bytes)


def note(period=0, inst=0, effect=0, param=0):
    return bytes([(inst & 0xF0) | (period >> 8), period & 0xFF,
                  ((inst & 0x0F) << 4) | effect, param])


def make(name, channels, patterns, orders, sig=b"M.K.", sample=SAMPLE):
    """patterns: a list of {(row, channel): note bytes}; orders: pattern numbers."""
    out = name.encode().ljust(20, b"\0")
    # Sample 1: looped, volume 64. The other 30 are empty.
    out += b"sample one".ljust(22, b"\0") + struct.pack(">HBBHH", len(SAMPLE) // 2, 0, 64, 0, len(SAMPLE) // 2)
    for _ in range(30):
        out += b"\0" * 22 + struct.pack(">HBBHH", 0, 0, 64, 0, 1)
    out += bytes([len(orders), 127]) + bytes(orders).ljust(128, b"\0") + sig
    for pat in patterns:
        for row in range(64):
            for ch in range(channels):
                out += pat.get((row, ch), note())
    return out + sample


C3 = 214
tone_pat = {(0, 0): note(C3, 1), (15, 0): note(effect=0xD)}
files = {
    "tone.mod": make("tone test", 4, [tone_pat], [0]),
    "speed.mod": make("speed test", 4, [{**tone_pat, (0, 1): note(effect=0xF, param=3),
                                         (8, 2): note(effect=0xF, param=0x96)}], [0]),
    "jump.mod": make("jump test", 4, [{(0, 0): note(C3, 1)}, {(7, 0): note(effect=0xB, param=0)}], [0, 1]),
    "six.mod": make("six channels", 6, [{(0, 5): note(C3, 1), (15, 0): note(effect=0xD)}], [0], sig=b"6CHN"),
}
files["trunc.mod"] = files["tone.mod"][:-8]
for fname, data in files.items():
    open(fname, "wb").write(data)
    print(fname, len(data))
