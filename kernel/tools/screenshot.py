#!/usr/bin/env python3
"""Take a screenshot of the Ace of Clubs' screen from the PC (task 12.3b).

    kernel/tools/screenshot.py [-w] [-d N] [--port PORT] out.png

Types `screenshot [-w] [-d N]` into sh over the UART (the window manager
must be running), reads the picture it prints as base64 between
"-----BEGIN FVB-----" and "-----END FVB-----", and writes two files:
out.fvb, the bytes exactly as the graphics card sent them (its own image
format, for the Help app), and out.png, decoded from it (for GitHub).

    -w          the focused window, frame included (default: the whole screen)
    -d N        the board waits N seconds first (to open a menu meanwhile)
    --port      the UART port (default: the CH340, /dev/serial/by-id/usb-1a86_*)

Opening the UART resets the board (the CH340's DTR/RTS lines drive its
auto-reset circuit, as for the board test battery), so the picture is of
the session that boot starts: the desktop, or what -d leaves time to open.
Needs Python 3 and pyserial (as the battery, test/board/run.py, whose UART
code this uses). The PNG is written with the standard library
only (zlib, struct): an 8-bit palette image in the card's 16 colors.
"""

import argparse
import base64
import os
import re
import struct
import sys
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
BEGIN, END = "-----BEGIN FVB-----", "-----END FVB-----"
TIMEOUT = 60   # seconds for the whole picture to arrive
WM_TRIES, WM_WAIT = 5, 2   # after the boot, the window manager starts within seconds

# The card's 16 colors, copied from the card's repository,
# tools/fvb-convert/fortuna.pal (JASC-PAL).
PALETTE = [
    (0, 0, 0), (0, 0, 194), (0, 61, 0), (0, 61, 194),
    (0, 157, 0), (0, 157, 194), (0, 218, 0), (0, 218, 194),
    (255, 0, 0), (255, 0, 194), (255, 61, 0), (255, 61, 194),
    (255, 157, 0), (255, 157, 194), (255, 234, 64), (250, 250, 250),
]

FVB_HEADER_SIZE = 9
FVB_VERSION = 1
FVB_RAW, FVB_RLE = 0, 1


def decode_fvb(data):
    """An FVB file as (width, height, pixels): pixels holds one palette
    index (0-15) per byte, row by row. A port of the card's fvb_decode()
    (src/images/fvb.c). Raises ValueError when the file is bad."""
    if len(data) < FVB_HEADER_SIZE or data[0:2] != b"FB":
        raise ValueError("not an FVB file (no \"FB\" header)")
    version, width, height, transparent, fmt = struct.unpack_from("<BHHBB", data, 2)
    if version != FVB_VERSION:
        raise ValueError(f"FVB version {version}, expected {FVB_VERSION}")
    if fmt not in (FVB_RAW, FVB_RLE):
        raise ValueError(f"unknown FVB format {fmt}")
    if not (transparent < 16 or transparent == 255):
        raise ValueError(f"bad transparent color {transparent}")
    body = data[FVB_HEADER_SIZE:]
    pixels = bytearray()
    if fmt == FVB_RAW:
        stride = (width + 1) // 2
        if len(body) != stride * height:
            raise ValueError(f"raw data is {len(body)} bytes, expected {stride * height} for {width}x{height}")
        for y in range(height):
            row = body[y * stride:(y + 1) * stride]
            for x in range(width):
                b = row[x // 2]
                pixels.append(b >> 4 if x % 2 == 0 else b & 0x0F)
        return width, height, bytes(pixels)
    at = 0
    for y in range(height):
        x = 0
        while x < width:
            if at == len(body):
                raise ValueError(f"RLE data ends in row {y}")
            run = (body[at] >> 4) + 1
            if x + run > width:
                raise ValueError(f"an RLE run crosses the end of row {y}")
            pixels += bytes([body[at] & 0x0F]) * run
            x += run
            at += 1
    if at != len(body):
        raise ValueError(f"{len(body) - at} bytes of RLE data left after the last row")
    return width, height, bytes(pixels)


def png_chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def encode_png(width, height, pixels):
    """An 8-bit palette PNG of width x height palette indices (one per byte)."""
    header = struct.pack(">IIBBBBB", width, height, 8, 3, 0, 0, 0)
    plte = b"".join(bytes(c) for c in PALETTE)
    rows = b"".join(b"\0" + pixels[y * width:(y + 1) * width] for y in range(height))
    return (b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", header) + png_chunk(b"PLTE", plte)
            + png_chunk(b"IDAT", zlib.compress(rows, 9)) + png_chunk(b"IEND", b""))


def extract_base64(text):
    """The bytes between the last BEGIN/END marker pair in text (terminal
    output: carriage returns, other lines around). Raises ValueError."""
    end = text.rfind(END)
    begin = text.rfind(BEGIN, 0, end) if end >= 0 else -1
    if begin < 0:
        raise ValueError("no -----BEGIN FVB----- ... -----END FVB----- block")
    body = re.sub(r"\s+", "", text[begin + len(BEGIN):end])
    try:
        return base64.b64decode(body, validate=True)
    except ValueError as e:
        raise ValueError(f"bad base64 between the markers: {e}") from None


def take(args):
    """Type the screenshot command into sh; the base64 block's bytes."""
    sys.path.insert(0, os.path.join(HERE, "..", "..", "test", "board"))
    import run   # the board battery's UART code (needs pyserial)

    board = run.Board(args.port, os.path.join(HERE, "..", "build", "screenshot"))
    try:
        # As for the battery: opening the CH340 resets the board, so this
        # waits for that boot, then for the window manager to start.
        board.after_boot(0)
        command = "screenshot" + (" -w" if args.w else "") + (f" -d {args.d}" if args.d else "")
        for attempt in range(WM_TRIES):
            start = board.enter(command)
            m = board.wait_for(re.escape(END) + r"|screenshot: ([^\r\n]*)\r?\n", TIMEOUT + args.d,
                               start=start)
            if m.group(0) == END:
                return extract_base64(run.clean(board.uart.text(start)))
            if "needs the window manager" not in m.group(1) or attempt == WM_TRIES - 1:
                raise ValueError(f"the board said: screenshot: {m.group(1)}")
            time.sleep(WM_WAIT)
    except (run.TestFailure, run.BoardCrash) as e:
        raise ValueError(str(e)) from None
    finally:
        board.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("png", help="the PNG to write (the FVB goes next to it, as .fvb)")
    parser.add_argument("-w", action="store_true", help="the focused window, frame included")
    parser.add_argument("-d", type=int, default=0, metavar="N", help="wait N seconds first")
    parser.add_argument("--port", default="/dev/serial/by-id/usb-1a86_*")
    args = parser.parse_args()
    if not args.png.endswith(".png"):
        parser.error("the output file must end in .png")
    if args.d < 0:
        parser.error("-d: seconds must be 0 or more")

    try:
        fvb = take(args)
        width, height, pixels = decode_fvb(fvb)
    except ValueError as e:
        sys.exit(f"screenshot.py: {e}")
    fvb_path = args.png[:-4] + ".fvb"
    with open(fvb_path, "wb") as f:
        f.write(fvb)
    with open(args.png, "wb") as f:
        f.write(encode_png(width, height, pixels))
    print(f"{args.png}, {fvb_path}: {width}x{height}, {len(fvb)} bytes of FVB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
