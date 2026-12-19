# Plan: compressed documents on the ROM disk (16.61)

## Goal

The build stores `doc/**/*.md` deflated in the `/sys` image (~1.19 MB -> ~0.48 MB),
and the ROM disk driver inflates such a file when it is opened. Programs see plain
files: Help, mdview, the links between pages, `cat`, `grep` work unchanged. The
mechanism is general (any file `rom.cmake` marks); 16.60 later uses it for programs.

## Decisions

filesystem.md "Compressed files on the ROM disk (16.61)" holds the what and why.
What the code needs beyond it:

- **Manifest** (`mkrom.py` input): `name<TAB>source[<TAB>z]`. Any third column other
  than `z` is an error naming the line. `rom.cmake`: `rom_add(name path [COMPRESS])`
  (macro at `kernel/main/rom.cmake` ~line 323) writes the `z`. Callers marking it: the
  doc loop (`rom_add("doc/${relative}" ...)`, ~line 385) for `.md` only, and the
  board fixture `tests/zipped.txt` (below).
- **mkrom.py** (`build()`, `kernel/tools/mkrom.py:43`): for a `z` file,
  `zlib.compress(data, 9)`; keep it only if `len(z) <= len(data) * 0.9`, else store
  the plain bytes with the compressed flag off. `flags` bit 0 = compressed, bit 1 =
  exec (`data[:4] == b"\x7fELF" or data[:2] == b"#!"`, on the plain bytes). Header
  format field: 2. Table entry `struct.pack("<IIIII", name_off, data_off, size,
  stored, flags)`; `size` = plain length, `stored` = bytes in the image (== `size`
  when plain); data alignment stays 4. Optional: print the bytes saved by compression
  in the existing summary line, if it has one.
- **fs_rom_dir.h / .c**: `FS_ROM_IMAGE_FORMAT 2`, `TABLE_ENTRY 20`.
  `fs_rom_file_t` gets `uint32_t stored` and `bool compressed`; `exec` now comes
  from the flags (delete `is_executable`, `fs_rom_dir.c:54`). New checks in
  `fs_rom_image_files`, with the entry number like the others: `data_off + stored`
  past the end ("data past the end"), a plain entry with `stored != size`
  ("entry N: stored size differs"), unknown flag bits ("entry N: unknown flags 0x.."). 
  `fs_rom_read()` keeps reading plain files only; the driver must not call it on a
  compressed one (either assert, or give it a `data`/`size` pair: DEVELOP's choice).
- **fs_rom.c**: `open_file_t` gets `uint8_t *buf` (NULL for a plain file). In
  `rom_open`, after the lookup and before taking a slot (no inflating inside the
  critical section): for a compressed file, `heap_caps_malloc(f->size,
  MALLOC_CAP_SPIRAM)` (size 0 can't happen: mkrom keeps empty files plain), a
  `malloc`ed `tinfl_decompressor` (`#include "miniz.h"` from esp_rom; ~11 KB, freed
  right after), `tinfl_init`, then one `tinfl_decompress(d, f->data, &in_len, buf,
  buf, &out_len, TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_COMPUTE_ADLER32 |
  TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF)`. Success only if the status is
  `TINFL_STATUS_DONE` and `out_len == f->size`; else free, log
  `"/sys/<path>: inflate failed (status %d, %u of %u bytes)"`, `EIO`. Allocation
  failure: log `"/sys/<path>: no memory to inflate %u bytes"`, `ENOMEM`. If no slot
  is free, free the buffer before `ENFILE`. `read`/`pread` copy from `buf` when set;
  `lseek`'s `SEEK_END` and `fill_stat` use `f->size` (already the plain size);
  `close` frees `buf`. Do **not** use `tinfl_decompress_mem_to_mem`: it puts the
  decompressor on the caller's stack, a program's task.
- The ESP32-S3 ROM has `tinfl_decompress` (`esp32s3.rom.ld`, `0x40000828`); the
  header is `~/esp/esp-idf/components/esp_rom/include/miniz.h`.

## Steps

1. **Smoke test (stop on failure).** The chip ROM's `tinfl` has never been used here.
   Before anything else, check it on the board with a throwaway call (e.g. a
   zlib-compressed string constant inflated at boot, or in a scratch build) that
   `TINFL_STATUS_DONE` and the bytes come back. If it fails or crashes, stop and
   report to Andre; don't vendor miniz without asking (new dependency).
2. `mkrom.py`: third manifest column, format 2, 20-byte entries, flags, the 10% rule.
   Host checks (`test/host.mk`, `$(B)/mkrom.ok` ~line 820): a third column other
   than `z` is refused; a `z` entry round-trips (`zlib.decompress` of the stored
   bytes == the source); a too-small `z` file (`hello.txt`) is stored plain.
3. `fs_rom_dir.c/.h`: format 2 reader, flags, the new checks. `kernel/fs/test/rom_fixture/`:
   add `zipped.txt` (a few KB of repetitive text) with `z` in `manifest.txt`, and mark
   `hello.txt` `z` too (kept plain). `test_fs_rom.c`: the fixture image's entries
   (`compressed`, `size`, `stored < size` for zipped, `stored == size` for hello,
   `exec` from the flags), and hand-built images for the new errors (unknown flag
   bits, plain with `stored != size`, compressed data past the end).
4. `fs_rom.c`: inflate at open, buffer reads, free at close, errors (as above).
5. `rom.cmake`: `rom_add(... COMPRESS)`; mark `doc/**/*.md` and the board fixture
   `programs/tests/zipped.txt` (new: ~30 KB of numbered lines, e.g.
   `seq -f "line %04g of the compressed fixture" 1 1000`, checked in).
6. Board test in `test/board/fs.t` (see Tests), docs (below), build, flash, run
   `fs`, `help` and `mdview` from the battery. Note in the commit message the image
   size before and after (`mkrom.py`'s or `ls -l rom.bin`).

## Tests

Host (`make test`): steps 2 and 3 above.

Board (`fs.t`, new `# --- compressed files` block; expected numbers taken from
the fixture when it is written):
- `wc -c /sys/tests/zipped.txt` and `ls -l /sys/tests/zipped.txt`: the plain size.
- `cksum /sys/tests/zipped.txt`: the host's `cksum` of the fixture.
- `sed -n 500p`, `tail -1` (seek near the end), `head -c 10`.
- `cat /sys/tests/zipped.txt /sys/tests/zipped.txt | wc -l`: two open one after the
  other, buffers freed (2000).
- `head -1 /sys/doc/README.md`: the landing page's title line.
- `cp /sys/tests/zipped.txt .; cmp /sys/tests/zipped.txt zipped.txt; echo $?` -> 0.
- `/sys/README` (a plain file) still reads as before (existing tests).

Inflate errors (`EIO`, `ENOMEM`) can't be provoked on the board: covered by review.
Add the block to `.claude/COVERAGE.md` under `fs.t`, and a hand check: open a few
Help pages, follow links, check they look as before.

## Docs

- `doc/internals/filesystems.md`: "The ROM disk" (compressed files, RAM while
  open, reads no longer always zero-copy) and "Image format" (format 2, the
  20-byte entry, flags; the exec paragraph now says `mkrom.py` sets the flag).
- `kernel/fs.h`'s comment on `/sys` if it says reads are always from mapped flash
  (`doc/internals/modules/kernel-fs.md` is generated from it).
- `.claude/modules/kernel/filesystem.md`: the ROM disk section (format, the open
  buffer) and the Code map lines for `fs_rom.c`, `fs_rom_dir.c`, `mkrom.py`.

## Open

- Load time of compressed programs and lualib files: 16.60.
- Whether a 62 KB inflate at each Help page open is noticeable: measure once
  (log the time in step 6) and note it in the commit message.
