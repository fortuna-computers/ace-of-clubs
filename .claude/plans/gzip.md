# Plan: zlib in the SDK, `gzip` and `gunzip` (task 3.15a)

## Goal
zlib in `sdk/zlib/` as an SDK library, and two programs `/sys/gzip` and
`/sys/gunzip` built on it. 3.15b (`tar.md`) then gives `tar -z`, and 9.10c
(`pixed-gzip.md`) gives pixed `.fvb.gz`.

## Decisions
coreutils.md, Decisions, "gzip, gunzip and tar (3.15)". What the code needs
beyond it:

- **zlib:** the latest release from zlib.net (1.3.1 or newer). Check the tarball's
  sha256 against the one published on the site. Copy in only the library (`*.c`,
  `*.h`, `LICENSE`); leave out `contrib/`, `examples/`, `test/`, the build files and
  `win32/`. Use the libvterm layout: `sdk/zlib/include/{zlib.h,zconf.h}`,
  `sdk/zlib/src/*.c` (plus the private headers), `sdk/zlib/LICENSE`,
  `sdk/zlib/README.ace` (version, URL, sha256, "copied unchanged", the files left
  out). No changes to upstream files; if something will not build, stop and tell
  Andre.
- **Build variables:** `ACE_ZLIB` in `sdk/ace.mk` and `sdk/ace-program.cmake`
  (the sources), with the include path added the way `ACE_VTERM` does it. zlib
  builds with `-w`, as vterm does (`kernel/main/rom.cmake:43`,
  `kernel/Makefile:129`).
- **The front-end** is one source, `programs/gzip/gzip.c`. `gunzip` is built from it
  with `-DGZ_DECOMPRESS` (`program_sources_gunzip`, `program_cflags_gunzip` in
  `rom.cmake`). Whether the ROM loop can build a program with no folder of its own,
  or needs an empty `programs/gunzip/` holding only the settings, is for DEVELOP to
  find in `rom.cmake:189-220`. Pick the smaller change and add a comment.
- **Usage:** `gzip [-cdfk1-9] [file...]`, `gunzip [-cfk] [file...]`. Usage errors
  print `usage: gzip [-cdfk1-9] [file...]` and exit 1.
  - No file, or `-`: stdin to stdout.
  - `-c`: write to stdout and keep the input.
  - `-d`: decompress.
  - `-f`: overwrite an existing output; write compressed data to a terminal; with
    `-c -d`, pass input that is not gzip through unchanged (zlib's `gzread` already
    reads plain input transparently, so `-cdf` needs no code of its own; without
    `-f`, input that is not gzip is an error: check `gzdirect()` after the first
    read).
  - `-k`: keep the input.
  - `-1`..`-9`: the level (default 6).
- **Names:** compressing `f` writes `f.gz`, and a name already ending in `.gz` is an
  error ("f.gz: already has .gz suffix"). Decompressing: `f.gz` -> `f`,
  `f.tgz` -> `f.tar`; any other name gives "f: unknown suffix". Not `-c`: an output
  that already exists without `-f` gives "f.gz: already exists" and that file is
  skipped. The input is removed only after the output is written and closed
  without error. On any error the partial output is removed.
- **Terminal check:** compressing to stdout when `isatty(1)` and not `-f`:
  "gzip: compressed data not written to a terminal (use -f)", exit 1.
- **Errors:** the message names the program, the file and the reason (`strerror`,
  or zlib's `gzerror` text for a corrupt stream, e.g.
  "gunzip: bad.gz: invalid stored block lengths"). It goes on with the next file;
  the exit code is 1 if any file failed, else 0.
- **I/O:** `gzdopen` on the fd (stdin/stdout or `open`ed files). Copy loop with a
  16 KB buffer, malloc'd (the stack is 8 KB). Multi-member `.gz` files decompress
  whole (zlib does it). No original name or time is stored in the header (no
  `-n`/`-N`).
- **Left out:** `-r`, `-l`, `-t`, `-n`, `-N`, `-S`, `-v`, `zcat` (use `gunzip -c`).

## Steps
1. Download the zlib tarball and verify it (sha256), then copy the files into
   `sdk/zlib/` as above, with `README.ace`.
2. `sdk/ace.mk`, `sdk/ace-program.cmake`: add `ACE_ZLIB` and its include path.
   `sdk/README.md`: one line listing it beside the others.
3. Host test `sdk/zlib/test/test_zlib.c`, built by `make test` (`kernel/Makefile`,
   next to the vterm rules at `:302-308`; zlib's sources with `-w`). Cases:
   - `crc32` of "123456789" is `0xCBF43926`;
   - `compress2`/`uncompress` round trip of 100 KB of mixed data;
   - a `gzopen`/`gzwrite`/`gzread` round trip through a temp file.
   This proves our build of zlib, not zlib itself.
4. `programs/gzip/gzip.c` as above, plus the `gunzip` build settings in `rom.cmake`.
   Stack: run `gzip -9` on a 1 MB file on the board and read the stack peak from the
   debug console's line for the process (doc/internals/memory.md). If it is over
   6 KB, set `program_stack_size_gzip` (and `_gunzip`) to 12288.
5. Fixtures (made on the PC with GNU tools, checked in): `programs/tests/hello.txt.gz`
   (`gzip -9 -n -c programs/tests/hello.txt`). If the ROM loop copies data files from
   `programs/tests/` the way it copies `hello.txt`, no build change is needed; check.
6. Board test `test/board/gzip.t` (format: `test/board/README.md`; scratch files
   under the folder `sbase.t` uses on `/sd`):
   - `gunzip -c /sys/tests/hello.txt.gz` prints `Hello from the ROM disk!` (made by
     GNU gzip: interoperability);
   - round trip: copy `hello.txt` to scratch, `gzip f`, then `f` is gone and `f.gz`
     exists; `gunzip f.gz`, then `cmp` with the original succeeds;
   - `-k` keeps the input; `-c` writes to stdout (`gzip -c f | gunzip -c` equals f);
     stdin to stdout with no file;
   - an empty file round-trips;
   - a 1 MB file (`seq 1 150000 > big`) round-trips at `-1` and `-9`, and the `-9`
     file is smaller (compare with `wc -c`);
   - `gzip f` when `f.gz` exists: error and exit 1; with `-f` it succeeds;
   - `gunzip f` (no suffix): "unknown suffix", exit 1;
   - `x.tgz` becomes `x.tar`;
   - corrupt input (`echo garbage > bad.gz; gunzip bad.gz`): error naming `bad.gz`,
     exit 1, no `bad` left behind;
   - `gzip -cdf` on a plain file prints it unchanged (what `tar -z` relies on for
     plain archives);
   - two files, one missing: the other is still done, exit 1.
   - The terminal check (`gzip` with stdout on the UART) only if the battery's
     stdout is a tty; else it goes in COVERAGE.md "Checks by hand".
7. Docs:
   - `doc/user/apps/posix/`: add `gzip`/`gunzip` to the tools table in `sbase.md`
     if that page lists non-sbase tools too; else a new page `gzip.md` linked from
     the folder's `README.md` and `doc/README.md`. Include the options, the names,
     what is left out, and that `tar -z` uses it.
   - New `doc/developer/zlib.md` (or next to the vterm text in
     `getting-started-sdk.md`, wherever SDK libraries are listed): `ACE_ZLIB`, the
     version, a link to zlib's manual (don't repeat it), memory (deflate at level 6
     takes about 256 KB of heap, inflate about 44 KB), and `gz*` on fds works.
   - `doc/README.md` tree.
8. `.claude/modules/apps/coreutils.md`: a short "gzip and zlib" section with a Code
   map (`sdk/zlib/` (upstream), `sdk/zlib/test/test_zlib.c`, `programs/gzip/gzip.c`).
   `.claude/COVERAGE.md`: `gzip.t` and what it leaves out. Add to `design.md`'s
   module index only if `sdk/zlib` doesn't fit under coreutils (it does: no row).
9. `make`, `make test`, `make board-test BOARD_TEST_ARGS="gzip boot"` (boot.t's
   `/sys` count must still pass), then commit. Delete this plan and update the
   3.15 row in `TASKS.md`.

## Open
- None.
