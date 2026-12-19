# zlib

The deflate/gzip library (`<zlib.h>`), version 1.4, is in the SDK as `sdk/zlib/`
(upstream's files, unchanged). The manual is zlib's own: <https://zlib.net/manual.html>.
This page says only what is particular to the system.

## Using it

Use it as a [shared library](shared-libraries.md), `z` (`/sys/lib/libz.so.1`):
`USES z` in CMake, `ACE_USES = z` in make. Or, static, add `ACE_ZLIB` (the
library's sources) to the program's sources: `SOURCES` in CMake, a prerequisite
in make, as for libvterm; then build the program with `-w` (see below). The SDK's compiler flags already
include the header path and define `HAVE_UNISTD_H` and `HAVE_STDARG_H` (what
zlib's `./configure` sets). zlib's sources warn under `-Wall -Wextra`, so build
the program with `-w`. `--gc-sections` drops what the program does not call.

    # CMake
    ace_program(mygz SOURCES mygz.c USES z)
    # or static
    ace_program(mygz SOURCES mygz.c ${ACE_ZLIB} CFLAGS -w)

## Notes

- The `gz*` calls work on file descriptors: `gzopen(path, ...)` and
  `gzdopen(fd, ...)`. `gzclose` closes the descriptor, so give `gzdopen` a
  `dup` of one you want to keep (stdout, for instance).
- The library allocates with the program's `malloc`, so it lives in PSRAM and is
  freed with the process. `deflate` at level 6 takes about 256 KB of heap (level
  1 less), `inflate` about 44 KB. A `gz` file adds a 16 KB buffer.
- No stack beyond the default 8 KB is needed: `gzip -9` peaks near 3 KB.
- The system's own users are [gzip and gunzip](../user/apps/posix/gzip.md).
