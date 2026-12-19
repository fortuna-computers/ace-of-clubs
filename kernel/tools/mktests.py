#!/usr/bin/env python3
"""Pack the test programs into /sys/tests.tgz (16.59).

usage: mktests.py MANIFEST OUT.tgz

MANIFEST is the ROM manifest's format (name<TAB>source path), with names like
"tests/hello". The archive is deterministic (sorted, fixed owner and
modes, gzip -9, mtime 2000-01-01), so the same inputs give the same bytes; OUT is rewritten only
if its bytes change, so a no-op build leaves rom.bin alone. Programs and
scripts (ELF or "#!") get mode 0755, as in mkrom.py; the rest 0644.
"""
import gzip
import io
import os
import sys
import tarfile


# 2000-01-01: FAT cannot hold a time before 1980 and tar's utimensat on /sd refuses it.
MTIME = 946684800


def entry(name, mode, kind):
    info = tarfile.TarInfo(name)
    info.type, info.mode, info.mtime = kind, mode, MTIME
    info.uid = info.gid = 0
    info.uname = info.gname = ""
    return info


def build(manifest):
    files = {}
    with open(manifest, encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            name, sep, src = line.rstrip("\n").partition("\t")
            if not sep:
                sys.exit(f"mktests: {manifest}:{n}: expected name<TAB>source")
            with open(src, "rb") as g:
                files[name] = g.read()
    names = set(files)
    for name in files:
        parent = os.path.dirname(name)
        while parent:
            names.add(parent)
            parent = os.path.dirname(parent)
    raw = io.BytesIO()
    with tarfile.open(fileobj=raw, mode="w", format=tarfile.USTAR_FORMAT) as tar:
        for name in sorted(names):
            if name not in files:
                tar.addfile(entry(name, 0o755, tarfile.DIRTYPE))
                continue
            data = files[name]
            info = entry(name, 0o755 if data[:4] == b"\x7fELF" or data[:2] == b"#!" else 0o644, tarfile.REGTYPE)
            info.size = len(data)
            tar.addfile(info, io.BytesIO(data))
    out = io.BytesIO()
    with gzip.GzipFile(filename="", mode="wb", fileobj=out, compresslevel=9, mtime=0) as z:
        z.write(raw.getvalue())
    return out.getvalue()


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    data = build(sys.argv[1])
    try:
        with open(sys.argv[2], "rb") as f:
            if f.read() == data:
                return
    except OSError:
        pass
    with open(sys.argv[2], "wb") as f:
        f.write(data)


main()
