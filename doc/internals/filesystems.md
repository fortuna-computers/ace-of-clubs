# File systems

## One tree

Paths are Unix-style on ESP-IDF's VFS. Every top-level name is a **mount point**,
and `/` is a read-only listing of them:

```
/
+-- sys     the ROM disk (read-only, built into the firmware)
+-- sd      the SD card's first FAT partition
+-- sd2     the second FAT partition, and so on
+-- tmp     the RAM drive (FAT in PSRAM, optional)
+-- mq      the message queues (a virtual directory)
```

The VFS keeps a table of registered file systems, each a path prefix plus a set of
functions; a path goes to the longest prefix that matches whole components.

## The ROM disk

`/sys` is an image in the `rom` flash partition (`kernel/main/rom.cmake` packs the
`programs/` folder into `rom.bin`; `make flash` writes it). The kernel maps the
partition through the flash MMU at mount, so a read of a plain file is a copy from mapped flash. A file the build marks compressed (today the `.md` pages of `/sys/doc`, CP/M's drives A: to D: in `/sys/cpm/A` to `/sys/cpm/D` and a test fixture) is stored deflated and inflated whole into a PSRAM buffer when it is opened, then read from there until `close`; programs see a plain file (`stat` and `ls -l` give the plain size and never inflate). `open` fails with `ENOMEM` when there is no RAM for the buffer, or `EIO` if the stored data is damaged, with the reason logged. It is read-only (`EROFS`) and has one level of
subdirectories (`demos`, `lualib`, `etc`, ...). Programs on it load from flash into
PSRAM like any other. `/sys/doc` holds the user documentation: every `doc/**/*.md`
page at the same relative path (and its `.png` pictures), so Help and the pages' links work
offline. `/sys/demos` holds the samples the documentation sends you to (`uidemo`, `catch`,
`html/`, `tone.wav`). The other folders: `/sys/sh` and `/sys/wm` (the programs), `/sys/games`
(the games), `/sys/chip8` (CHIP-8 programs, with `tests/`), `/sys/fonts` (FVF font files and their licenses), `/sys/zcode` (Z-machine
stories), `/sys/cpm` (CP/M's drives A: to D:), `/sys/scrsavers` (screen savers), `/sys/lib` (the
shared libraries), `/sys/lualib` (Lua modules) and `/sys/etc` (default configuration:
themes, bookmarks, the Start menu).

**Test programs.** The programs the board test battery runs (`programs/tests/`: `hello`,
`gputest`, the Lua test scripts, image and sound fixtures) are not on the disk as files:
the build packs them into one compressed archive, `/sys/tests.tgz`. To use one, unpack
it onto the SD card: `tar -xzf /sys/tests.tgz -C /sd` gives `/sd/tests/`. The battery
runner does it by itself when the archive on the card differs from the firmware's.
`/sys/tests/zipped.txt` is the one test file left on the disk (the fixture for compressed
files) and the loader's test libraries stay in `/sys/lib`.

The mount is refused, with the reason on the terminal and in the log (then `/sys/init`
is missing and kshell starts), when the partition is blank, the magic or format is
wrong, the image was built for another `ACE_API_VERSION` than the kernel's (all
three end with "run make flash"), or the table is damaged. The boot log line
shows when the image was built: `/sys: 299 files, 5169232 bytes, image of 2026-12-14 15:59, read-only`.

**Image format.** The image is written by `kernel/tools/mkrom.py` and read in
place by `fs_rom_image_header` / `fs_rom_image_files` (`kernel/fs/fs_rom_dir.h`).
All integers are little-endian 32-bit; offsets count from the image's start.

| Offset | Field | Meaning |
|---|---|---|
| 0 | magic | the bytes `AROM` |
| 4 | format | 2 |
| 8 | api | `ACE_API_VERSION` the programs were built against |
| 12 | count | number of files (0 is allowed) |
| 16 | image_size | bytes of the whole image |
| 20 | built | 24 bytes, `"YYYY-MM-DD HH:MM"`, NUL-padded; display only |
| 44 | reserved | 0 |
| 48 | table | `count` entries of `name_off, data_off, size, stored, flags` (20 bytes each), sorted by name (`strcmp`), names unique |
| then | names | each NUL-terminated, with its folder (`"tests/hello"`) |
| then | data | each file's stored bytes, starting 4-byte aligned |

`size` is the file's length as programs see it; `stored` is the bytes kept in the
image (the same unless the file is compressed, then a zlib stream). `flags`: bit 0
compressed, bit 1 executable; other bits are refused.

The reader refuses a wrong magic (a blank partition is reported as such), format or
API version, and names the first bad table entry (data past the end, unterminated
name, names out of order, a plain file whose `stored` differs from `size`, unknown flags). One path component is at most 31 bytes; whole names have
no limit.

A file on `/sys` is executable (`0555`) when its flags say so, else `0444`;
`mkrom.py` sets the flag when the file's bytes start with `\x7fELF` or `#!`.
`mkrom.py` compresses (zlib, level 9) only the files the manifest marks (`rom_add(...
COMPRESS)` in `rom.cmake`), and keeps one plain unless that saves at least 10%.

## FAT on the SD card

FAT is FatFs through the VFS. The card is read through `fs_disk.c`, which gives each
FatFs drive a **window** of the card (one partition), so FatFs never looks for
partitions itself. `fs_mbr.c` finds the volumes in sector 0 (MBR, or a FAT boot
sector for a card with no table); types 01, 04, 06, 0B, 0C and 0E. exFAT is off and
GPT disks are not read.

- One FatFs drive and one VFS entry (16 open files) per partition, up to four.
- Names are UTF-8 (FAT keeps long names as UTF-16).
- File locks are on: renaming or removing an open file fails instead of corrupting
  the volume. FatFs refuses a second open of a file open for writing; the kernel
  shares one VFS descriptor per path, so one writer and any number of readers work.
- Formatting writes a new MBR (the partition at sector 8192, 4 MiB, for the cards'
  erase blocks) and a FAT32 file system. Cards under about 32 MB are refused.
- **Mode bits.** The VFS reports every FAT file as `0777`; the kernel's `stat`
  and `fstat` replace the bits with `fs_file_mode` (`kernel/fs/fs_attr.c`): the
  **System** attribute (0x04) is the execute bit (`0111`) and the **read-only**
  attribute clears the write bits (`0222`). `chmod` sets the two attributes with
  FatFs's `f_chmod`. Every OS and fsck keeps the System bit; FatFs's `f_sync`
  keeps it too. A file created with an execute bit in its mode gets the System bit.
- Removing the card: `eject` (kshell, or `ace_fs_eject`) unmounts it; with files
  open it refuses unless forced. A forced eject closes the open files: their
  holders get `EIO` from then on (a later `close` still works), and a remounted
  card never shares a descriptor number with them.

## The RAM drive

`/tmp` is FAT on a block of PSRAM, mounted the same way as a card partition (FatFs
drive, VFS entry with 16 open files), so folders, mode bits, file locks, `df` and a
forced unmount work as on the card. Its disk driver (`kernel/fs/fs_ram.c`) is a
`memcpy` into the block; sectors are 512 bytes and the file system is made by
`f_mkfs` (FAT12 at 1 MB, one FAT, 1 KB clusters, no partition table).

- One drive, 64 KB to 4 MB (rounded up to 4 KB), taken from PSRAM when created and
  owned by the kernel, not by any process. The whole size is reserved, used or not;
  the 4 MB cap leaves programs at least half of the PSRAM.
- Created by `init` at boot from `fs.tmp_size`, or by [`ace_fs_ram_create`](../developer/ace/ace-fs.md#ace_fs_ram_create) and the
  [`ramdisk`](../user/apps/shell/ramdisk.md) program; deleted by `ace_fs_ram_delete` (with files open it
  refuses unless forced, as `eject` does). Its files are lost at delete and at reset.
- In `ace_fs_mounts` it is the last entry, with slot -1 and the FAT type.

## Descriptors and open files

A program sees **file descriptors**: small numbers in the process's table (16
entries) that point to kernel *open files*. An open file has a kind and a table of
operations (read, write, seek, close, stat, poll):

| Kind | Notes |
|---|---|
| terminal | descriptors 0, 1, 2 by default; line editing, raw mode |
| VFS file | a file on `/sys` or the card |
| directory | a descriptor holding its path, for the `*at` calls |
| pipe | a 4 KB ring buffer in PSRAM |
| pty master | see [IPC](ipc.md) |
| socket | lwIP, see [Networking](networking.md) |
| message queue | see [IPC](ipc.md) |
| PCM stream | write-only, from `ace_pcm_open`; see [ace/audio.h](../developer/ace/ace-audio.md) |
| memory file | `tmpfile`, `fmemopen` |

Open files are **reference counted**: descriptors 0 to 2 share one terminal file,
and each stdio stream holds its own reference. The last holder really closes it.
Reads and writes that wait (a terminal, a pipe) wake every 100 ms to check whether
the process was told to stop.

Pages: [kernel-fs](modules/kernel-fs.md), [kernel-file](modules/kernel-file.md).
