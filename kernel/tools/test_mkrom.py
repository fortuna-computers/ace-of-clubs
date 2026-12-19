#!/usr/bin/env python3
"""Check an image mkrom.py wrote from fs/test/rom_fixture/manifest.txt: a "z"
file round-trips through zlib, and one too small to pay stays plain.
usage: test_mkrom.py IMAGE"""
import struct
import sys
import zlib

img = open(sys.argv[1], "rb").read()
count = struct.unpack_from("<I", img, 12)[0]
table = {}
for k in range(count):
    name_off, data_off, size, stored, flags = struct.unpack_from("<IIIII", img, 48 + 20 * k)
    name = img[name_off:img.index(0, name_off)].decode()
    table[name] = (data_off, size, stored, flags)

data_off, size, stored, flags = table["zipped.txt"]
want = open("fs/test/rom_fixture/zipped.txt", "rb").read()
assert flags & 1 and stored < size == len(want), table["zipped.txt"]
assert zlib.decompress(img[data_off:data_off + stored]) == want
data_off, size, stored, flags = table["hello.txt"]
assert flags == 0 and stored == size, table["hello.txt"]
print("ok")
