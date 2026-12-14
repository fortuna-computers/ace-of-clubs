# 16.6a ROM image format: writer and reader (host only)

Task 16.6a in `TASKS.md`; 16.6b ([`rom-partition.md`](rom-partition.md)) puts it on the board.
Model: Sonnet. Effort: S.

## Goal
Define the on-flash image of the ROM disk (`/sys`), write it with a Python script and read
it with plain C, both checked by `make test`. Nothing on the board or in the firmware build
changes yet: the firmware still `#embed`s `/sys` (`kernel/main/rom.cmake`).

## Decisions
- filesystem.md "ROM disk in its own partition (16.6)" (the why; Andre's picks).
- Exact format, all integers little-endian `uint32_t`, offsets from the image's start:

  | Offset | Field | |
  |---|---|---|
  | 0 | magic | the 4 bytes `AROM` |
  | 4 | format | 1 (`FS_ROM_IMAGE_FORMAT`) |
  | 8 | api | `ACE_API_VERSION` the programs were built against |
  | 12 | count | number of files (0 is allowed) |
  | 16 | image_size | bytes of the whole image |
  | 20 | built | `char[24]`, build time `"YYYY-MM-DD HH:MM"`, NUL-padded; display only |
  | 44 | reserved | 0 |
  | 48 | table | `count` entries of `{name_off, data_off, size}` (12 bytes each), sorted by name (`strcmp`), names unique |
  | after | strings | the names, each NUL-terminated (`"sh/ls"`, `"doc/user/apps/shell/ssh.md"`): any length |
  | after | data | each file's bytes, starting 4-byte aligned |

  `FS_ROM_NAME_MAX` (31) stays the limit of one path component (build-time check in
  `rom.cmake`, filesystem.md "ROM file names"); whole names are not limited by the format.
- Reader interface, added to `kernel/fs/fs_rom_dir.h` (plain C, no ESP-IDF):
  ```c
  #define FS_ROM_IMAGE_FORMAT 1
  #define FS_ROM_HEADER_SIZE  48

  typedef struct {
      uint32_t api;          // ACE_API_VERSION of the programs
      uint32_t count;        // files
      uint32_t image_size;   // bytes
      char built[24];        // "2026-12-14 15:42", NUL-terminated
  } fs_rom_header_t;

  // Check the header at img (len bytes readable, at least FS_ROM_HEADER_SIZE):
  // magic, format, api == kernel_api, image_size >= header + table. On false,
  // err holds the reason ("no ROM image (blank partition)" when the magic bytes
  // are all 0xFF, "not a ROM image", "image format 2, kernel reads 1",
  // "image built for API 2, kernel has API 1").
  bool fs_rom_image_header(const void *img, size_t len, uint32_t kernel_api,
                           fs_rom_header_t *out, char *err, size_t errlen);

  // Check the table of a header-checked image (len >= h->image_size) and fill
  // files[h->count] with pointers into img. On false, err names the entry
  // ("entry 17: data past the end", "entry 3: name not terminated",
  // "entry 5: names out of order").
  bool fs_rom_image_files(const void *img, size_t len, const fs_rom_header_t *h,
                          fs_rom_file_t *files, char *err, size_t errlen);
  ```
  Each check: `image_size <= len`; name_off inside the strings range and its NUL before
  image_size; name non-empty; `data_off + size` does not overflow and is `<= image_size`;
  `strcmp(prev, name) < 0`. Read fields with `memcpy` (no unaligned casts).
- Writer: `kernel/tools/mkrom.py` (Python 3 standard library only; ESP-IDF's environment has it):
  `mkrom.py --api N --built "YYYY-MM-DD HH:MM" [--max-size BYTES] MANIFEST OUT`.
  MANIFEST: one file per line, `name<TAB>source path`. It sorts by name, fails (exit 1,
  message naming the line) on a duplicate or empty name, a missing source, or an image larger
  than `--max-size`; writes OUT only if its bytes changed (so make/ninja see no change on a
  no-op rebuild). Prints nothing on success.

## Steps
1. `fs_rom_dir.h`/`.c`: the two functions above. Update the header's top comment: the table
   now comes from a flash image (keep `fs_rom_file_t` and the lookup functions unchanged;
   leave the `extern fs_rom_files` declarations: 16.6b removes them).
2. `kernel/tools/mkrom.py`.
3. Host tests in `kernel/fs/test/test_fs_rom.c` (a small helper builds images in a buffer):
   a good image of 3 files (one in `tests/`, one empty) parses and `fs_rom_find`/`fs_rom_read`
   work through it; an empty image (count 0); each refusal: len < 48, magic all 0xFF (blank
   message), other bad magic, format 2, wrong api, image_size > len, image_size smaller than
   the table, name_off out of range, name without NUL, empty name, data past the end,
   `data_off + size` overflowing, names out of order, duplicate name. Check the message text
   of at least the blank, API and entry cases.
4. Writer and reader together: `test/host.mk` gets a step that runs `mkrom.py` on a fixture
   manifest (`kernel/fs/test/rom_fixture/`: 3 small files including an empty one and one in a
   subfolder) into `build/host/`, and a test (`test_fs_rom_image` in the same C file, reading
   the path from argv or a `-D`) that parses it and checks every name, size and byte. Also a
   check that `mkrom.py` fails on a duplicate name and on `--max-size` too small (shell lines
   in the host.mk rule are enough).
5. Docs: `doc/internals/filesystems.md` "The ROM disk" gets the format table (it is what the
   kernel reads); `.claude/modules/kernel/filesystem.md` Code map: add `tools/mkrom.py`.

## Tests
`make test` (host). No board run: the firmware is unchanged.

## Open
Nothing.
