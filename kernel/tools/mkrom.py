#!/usr/bin/env python3
"""Write the ROM disk image (format: doc/internals/filesystems.md, "The ROM disk").

usage: mkrom.py --api N --built "YYYY-MM-DD HH:MM" [--max-size BYTES] MANIFEST OUT

MANIFEST has one file per line: name<TAB>source path. OUT is rewritten only if
its bytes change, so the build sees no change on a no-op rebuild.
"""
import argparse
import os
import struct
import sys

HEADER = 48
ENTRY = 12


def die(msg):
    print("mkrom: " + msg, file=sys.stderr)
    sys.exit(1)


def read_manifest(path):
    files = {}
    with open(path, encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            line = line.rstrip("\n")
            if not line:
                continue
            name, sep, src = line.partition("\t")
            if not sep or not name:
                die(f"{path}:{n}: expected name<TAB>source, with a non-empty name")
            if name in files:
                die(f"{path}:{n}: duplicate name {name!r}")
            try:
                with open(src, "rb") as g:
                    files[name] = g.read()
            except OSError as e:
                die(f"{path}:{n}: {src}: {e.strerror}")
    return files


def build(files, api, built):
    names = sorted(files, key=lambda s: s.encode("utf-8"))   # strcmp order
    strings = b""
    name_off = {}
    base = HEADER + len(names) * ENTRY
    for name in names:
        name_off[name] = base + len(strings)
        strings += name.encode("utf-8") + b"\0"
    pos = base + len(strings)
    table = b""
    data = b""
    for name in names:
        pad = -pos % 4
        data += b"\0" * pad
        pos += pad
        table += struct.pack("<III", name_off[name], pos, len(files[name]))
        data += files[name]
        pos += len(files[name])
    head = struct.pack("<4sIIII24s4x", b"AROM", 1, api, len(names), pos,
                       built.encode("ascii"))
    assert len(head) == HEADER, len(head)
    return head + table + strings + data


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--api", type=int, required=True)
    ap.add_argument("--built", required=True)
    ap.add_argument("--max-size", type=lambda v: int(v, 0))
    ap.add_argument("manifest")
    ap.add_argument("out")
    a = ap.parse_args()
    if len(a.built) > 23:
        die("--built is longer than 23 characters")
    image = build(read_manifest(a.manifest), a.api, a.built)
    if a.max_size is not None and len(image) > a.max_size:
        die(f"image is {len(image)} bytes, over the limit of {a.max_size}")
    try:
        with open(a.out, "rb") as f:
            if f.read() == image:
                return
    except OSError:
        pass
    with open(a.out, "wb") as f:
        f.write(image)


main()
