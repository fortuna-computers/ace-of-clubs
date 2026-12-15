#!/usr/bin/env python3
# Makes tone.wav: 0.5 s, 8000 Hz, 8-bit mono, a 440 Hz sine at half scale.
# Run once in programs/tests/; the result is checked in (audio.t plays it).
import math
import wave

with wave.open("tone.wav", "wb") as w:
    w.setnchannels(1)
    w.setsampwidth(1)
    w.setframerate(8000)
    w.writeframes(bytes(128 + int(64 * math.sin(2 * math.pi * 440 * i / 8000)) for i in range(4000)))
