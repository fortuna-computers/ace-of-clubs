# Plan: 9.12a The documentation in the ROM disk (`/sys/doc`)

## Goal
Every `doc/**/*.md` is in the firmware as `/sys/doc/<same relative path>`, so
Help (9.12c) reads `/sys/doc/README.md` and the relative links between pages
resolve. Build change only: no kernel code expected.

## Decisions
DECISIONS "Documentation on the device (9.12a)". For the code:
- Only `*.md`; `doc/**/img/`, PNG and FVB files are left out.
- Table names `doc/user/apps/gui/term.md` (no leading slash), like
  `etc/themes/dark.conf` today.

## Checked against the code
- The ROM disk already handles nested folders by name prefix: `fs_rom_find`
  matches full names, `fs_rom_dir_next` reports each subfolder once
  (`kernel/fs/fs_rom_dir.c:10`, `:48`). A directory path may be up to 62 bytes
  (`dir_prefix`, `fs_rom_dir.c:28`); the deepest `doc` folder is
  `/doc/developer/examples` (23).
- `rom.cmake`'s 31-byte limit (`rom_name_max`, `kernel/main/rom.cmake:19`) is
  checked on the last component only; doc file names are short, but keep the
  check for them. The longest full path today is 38 bytes: check that nothing
  in `fs_rom.c` copies a full name into a `FS_ROM_NAME_MAX` buffer (`rom_dir_t
  .path` is `2 * FS_ROM_NAME_MAX + 2`, fine); if something does, stop and tell
  Andre (a kernel change).
- `rom_subdirs` is "one level, and the list is fixed" (`rom.cmake:176`): the docs
  get their own loop instead, not a `rom_subdirs` entry.

## Steps
1. `kernel/main/rom.cmake`: after the programs loop, `file(GLOB_RECURSE doc_paths
   CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/../../doc/*.md")`, sort, and for
   each append to `rom_data`/`rom_table` as the loop does (`#embed`, name
   `doc/${relative}`), with the name-length and quote checks. A comment saying
   why (DECISIONS title) and that images are left out.
2. `test/board/boot.t`: new checks: `ls /sys/doc` lists `README.md developer
   internals user`; `head -1 /sys/doc/README.md` prints
   `# Ace of Clubs documentation`; `ls /sys/doc/user/apps/gui` lists the `.md`
   files and no `img`. The `/sys` count check (`boot.t:28`, `[4-9][0-9]`) still
   holds; check it does.
3. If 1.7 is already in, its exact `ls /sys` check needs `doc`; else its plan
   already says so.
4. Docs: `doc/internals/build.md` (the ROM disk gets `doc/`'s pages),
   `doc/internals/filesystems.md` (`/sys/doc`), `doc/user/files.md` if it lists
   `/sys`'s folders.
5. `make` (check the firmware size change in the build output: ~345 KB),
   `make test`, `make board-test BOARD_TEST_ARGS="boot"`; delete this plan;
   update the `TASKS.md` row.

## Tests
- Above (boot.t). Also by hand: `cat /sys/doc/developer/examples/ex-winsize.md`
  (the longest path).

## Open
- Pages stay uncompressed (DECISIONS "Documentation on the device (9.12a)").
