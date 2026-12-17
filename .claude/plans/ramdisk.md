# Plan 14.25a: RAM drive `/tmp` (kernel, SDK calls, `ramdisk`, boot)

## Goal

A RAM drive mounted at `/tmp`: a block of PSRAM formatted as FAT and mounted through
the same FatFs + VFS path as the SD card. The new SDK calls `ace_fs_ram_create` and
`ace_fs_ram_delete` create and delete it, the `ramdisk` program wraps them, and
`init` creates a 1 MB drive at boot (config key `fs.tmp_size`). 14.21 is merged into
this task.

## Decisions

The entry is `modules/kernel/filesystem.md` "RAM drive `/tmp` (14.25)". What the code
also needs:

- The SDK calls, in `sdk/include/ace/fs.h` (after `ace_fs_partitions`), exported in
  `sdk/symbols.txt` as `ace_fs_ram_create proc_ace_fs_ram_create` and
  `ace_fs_ram_delete proc_ace_fs_ram_delete`:
  ```c
  // Create the RAM drive: take `bytes` of PSRAM (rounded up to 4 KB), format
  // it as FAT and mount it at /tmp. Its files are lost on delete or reset.
  // EEXIST: already there. ENOMEM: not enough PSRAM. EINVAL: size under
  // 64 KB or over 4 MB.
  int ace_fs_ram_create(uint32_t bytes);

  // Unmount /tmp and free its memory. EBUSY: files are open on it, unless
  // force (as ace_fs_eject). Not there: success.
  int ace_fs_ram_delete(bool force);
  ```
- Kernel side (`kernel/fs.h`): `esp_err_t fs_ram_create(uint32_t bytes)` and
  `esp_err_t fs_ram_delete(bool force)`, and `#define FS_RAM_MIN (64 * 1024)`,
  `FS_RAM_MAX (4 * 1024 * 1024)` and `FS_RAM_ALIGN 4096`. Errors map like the card's
  calls in `proc_ace.c` (`fail()`): `ESP_ERR_INVALID_STATE` (exists) -> EEXIST,
  `ESP_ERR_NO_MEM` -> ENOMEM, `ESP_ERR_INVALID_ARG` -> EINVAL, open files on delete
  -> EBUSY. Check how `fail()` maps today (`kernel/proc/proc_ace.c`) and add only the
  cases it lacks, keeping the card calls' errno unchanged.
- In `fs_mounts()`, `/tmp` comes after the card's mounts (`/sys`, `/sd`..., `/tmp`:
  path order). It has `slot = FS_SLOT_NONE` (-1 in `ace_mount_t`), type
  `"FAT12"`/`"FAT16"` from FatFs, read-write, and free space from `esp_vfs_fat_info`.
- FAT layout: `f_mkfs` with `{ .fmt = FM_ANY | FM_SFD, .n_fat = 1, .au_size = 1024 }`.
  Sectors are 512 bytes. The work buffer is the existing `FORMAT_WORK` malloc.
- Memory: `heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM)`, held by `fs` (no process
  owns it), and freed by delete. Zero it before `f_mkfs` is not needed (mkfs writes
  what FAT needs).
- Boot: `[fs] tmp_size = 1M` in `/sys/etc/system.conf`, with a comment. `init`
  reads it with `ace_config_get("fs", "tmp_size", "1M", ...)` before starting sh. An
  empty value or `0` means no drive. A bad value or a failed create prints
  `init: fs.tmp_size: <reason>` on stderr, and boot goes on.
- Size syntax (the program and init share it): a decimal number with an optional
  `K` or `M` suffix (either case), with no spaces and no other suffix (`B`, `KB`,
  `G` are refused). Put it in a new shared helper
  `sdk/util/size_util.{h,c}`: `int size_parse(const char *s, uint32_t *out)`, which
  returns 0, or -1 with errno EINVAL for a bad syntax or an overflow. The 64 KB-4 MB
  range is the kernel's check, not the parser's.

## Code facts (checked)

- `kernel/fs/fs.c:60` `mount_volume()` is how a card partition is mounted:
  `ff_diskio_get_drive`, `fs_disk_attach`, `esp_vfs_fat_register` (16 files),
  `f_mount`. `fs.c:106` `unmount_volume()` reverses it. `fs.c:271`
  `close_open_files()` does the forced close (`file_vfs_detach` first, 16.13), and
  `fs.c:256` `fs_sd_open_files()` does the count by path (`open_fds`).
- `kernel/fs/fs_disk.c` is the card's diskio (windows over `sd_read`/`sd_write`).
  The RAM drive needs its own `ff_diskio_impl_t` (memcpy into the block, with the
  same bounds check). Don't bend the card windows to fit it.
- `fs.c:117` `fs_fat_drive_path()` walks only `mounts[]`, so the mode bits (16.7,
  `fs_attr.c`) need it to find `/tmp` too, or `chmod +x` won't work there.
- `fs.c:363` `fs_mounts()`: `/sys`, then the card's mounts.
- `kernel/sdkconfig.defaults:18` has `CONFIG_FATFS_VOLUME_COUNT=4`, which becomes 5.
  `:25` has `CONFIG_FATFS_FS_LOCK=80`, which becomes 96 (another 16 files). Also check
  `CONFIG_VFS_MAX_COUNT` (default 8; the entries are `""`, `/sys`, up to four
  `/sdN`, `/mq`, plus ESP-IDF's own console/UART/socket entries). If one more entry
  doesn't fit, raise it in `sdkconfig.defaults` and say why in a comment.
- `programs/init/init.c:131` reads `init.session` with `ace_config_get`. Create the
  drive just before that point, so sh, wm and the services all see `/tmp`.
- `test/board/boot.t:16` (`ls / | sort`) lists the mount points, so it gains `tmp`.
  Check the other expected `/` listings (`ipc.t:10` greps only `mq`) and anything
  that prints `df`.

## Steps

1. **Kernel.** Add a new file `kernel/fs/fs_ram.c`, with the diskio for the block
   (read/write as `memcpy` with a bounds check, `GET_SECTOR_COUNT`,
   `GET_SECTOR_SIZE` 512, `CTRL_SYNC` OK). Its create does the following:
   - validate the size and round it up to 4 KB;
   - refuse if the drive already exists;
   - allocate the block;
   - get a drive, attach it, `f_mkfs`, register the VFS entry and `f_mount`;
   - undo everything on any failure.

   Delete counts the open files (like `fs_sd_open_files`, for `/tmp`), refuses
   without force, and otherwise does `close_open_files` and the unmount, then frees
   the block. Share `close_open_files`/`open_fds`/`drive_name`/`fat_type_name`
   through the private `fs_fat.h` rather than copying them. Hook `/tmp` into
   `fs_fat_drive_path()` and `fs_mounts()`, and make the sdkconfig changes above.
   Log one line at create (`/tmp: RAM drive, 1024 KB, FAT12`) and one at delete.
2. **SDK.** Add the `ace/fs.h` declarations, the `symbols.txt` lines, and
   `proc_ace_fs_ram_create/delete` in `kernel/proc/proc_ace.c`. No Lua binding.
3. **Size helper.** `sdk/util/size_util.{h,c}` with a host test (see Tests).
   Follow how `sdk/util/` is built and host-tested today (`path_util`).
4. **Program `ramdisk`** (`programs/sh/ramdisk/ramdisk.c`, `/sys/sh/ramdisk`):
   - `ramdisk` with no arguments prints `/tmp: 1024 KB, 1003 KB free` (from
     `ace_fs_mounts`), or `no RAM drive`. Either way it exits 0.
   - `ramdisk create [SIZE]` uses 1M when no SIZE is given.
   - `ramdisk delete [-f]`.
   - Errors print `ramdisk: <what>: <strerror>` and exit 1. Bad usage (a size
     `size_parse` refuses, or an unknown word) prints a usage line and exits 2. On
     EBUSY the message is `ramdisk: files are open on /tmp; use -f`.
5. **Boot.** Add the `[fs]` section with `tmp_size = 1M` and a comment to
   `programs/etc/system.conf` (find its real path with `find programs -name
   system.conf`). Make `init` create the drive at boot.
6. **Docs.** Update the `doc/` pages listed below and the Code map in
   `modules/kernel/filesystem.md`, adding `fs_ram.c`.
7. **Tests.** Write them (below), then run `make test`, the build and
   `make board-test BOARD_TEST_ARGS="ramdisk boot fs"`. Fix any other `.t` file
   whose expected `/` or `df` listing changed.
8. **TASKS.md and commit.** Move 14.25a (and 14.21, as "merged into 14.25") to
   Part 2, delete this plan file, commit and push.

## Tests

- Host (`size_util`): `64K`, `1M`, `1m`, `512k` and `65536` are accepted. Refused
  with EINVAL: `""`, `K`, `1.5M`, `-1M`, `1G`, `1KB`, `1M ` (trailing space), and
  `99999999999` (overflow).
- Board, a new `test/board/ramdisk.t`. `/tmp` already exists at boot (1M), so the
  file starts by checking it and ends by restoring it:
  - `ramdisk` shows `/tmp: 1024 KB, ...`, and `df` lists `/tmp`.
  - `ramdisk create 1M` fails with EEXIST and exits 1.
  - Write a file and read it back (`echo hi > /tmp/a; cat /tmp/a`), then
    `mkdir -p /tmp/x/y`, `mv`, and `rm`.
  - Executable: `cp /sys/tests/hello /tmp/h; chmod +x /tmp/h; /tmp/h` prints the
    hello line.
  - Busy: `sh -c 'sleep 5 > /tmp/held' &`, or another way to hold a file open (see
    the patterns in `fs.t`). While it's open, `ramdisk delete` gives EBUSY and exits
    1, and `ramdisk delete -f` succeeds.
  - After the delete, `ls /tmp` gives ENOENT, `ramdisk` says `no RAM drive`, and a
    second `ramdisk delete` exits 0.
  - `ramdisk create 32K` gives EINVAL, `ramdisk create 5M` gives EINVAL, and
    `ramdisk create 1G` and `ramdisk create abc` give a usage error.
  - `ramdisk create 256K` succeeds and `ramdisk` shows `256 KB`. The file written
    earlier is gone (`ls /tmp` is empty).
  - Last step: `ramdisk delete; ramdisk create` (back to 1M).
- `boot.t`: `ls /` includes `tmp`.
- ENOMEM is not tested on the board (it would need 8 MB of PSRAM in use).
- Add the new file's checks and what it leaves out to `COVERAGE.md`.

## Docs (DEVELOP updates)

- `doc/developer/ace/ace-fs.md`: the two calls.
- `doc/user/files.md` and `doc/internals/filesystems.md`: `/tmp` in the tree and a
  "RAM drive" section (FAT on PSRAM, the size limits, lost at reset, created at boot
  by `fs.tmp_size`).
- A new page `doc/user/apps/shell/ramdisk.md`, linked from `doc/README.md` and
  `doc/user/apps/shell/README.md`.
- `doc/user/apps/shell/init.md` and `config.md`, wherever the keys are listed: the
  key `fs.tmp_size`.
- `doc/internals/memory.md`: the RAM drive's PSRAM block (1 MB by default, owned by
  the kernel).
- `doc/internals/modules/kernel-fs.md` is generated from `kernel/fs.h`'s comments,
  so regenerate it as the build does.

## Open

- Nothing provisional. Later, if a need shows up: a Lua binding, more than one RAM
  drive, and a `ramdisk` resize.
