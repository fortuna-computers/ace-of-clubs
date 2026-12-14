# File systems

## One tree

Paths are Unix-style on ESP-IDF's VFS. Every top-level name is a **mount point**,
and `/` is a read-only listing of them:

```
/
+-- sys     the ROM disk (read-only, built into the firmware)
+-- sd      the SD card's first FAT partition
+-- sd2     the second FAT partition, and so on
+-- mq      the message queues (a virtual directory)
```

The VFS keeps a table of registered file systems, each a path prefix plus a set of
functions; a path goes to the longest prefix that matches whole components.

## The ROM disk

`/sys` is a table of files compiled into the firmware (`kernel/main/rom.cmake`
packs the `programs/` folder). It is read-only (`EROFS`) and has one level of
subdirectories (`tests`, `lualib`, `etc`). Programs on it load from flash into
PSRAM like any other. `/sys/doc` holds the user documentation: every `doc/**/*.md`
page at the same relative path (no images), so Help and the pages' links work
offline.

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
- Removing the card: `eject` (kshell, or `ace_fs_eject`) unmounts it; with files
  open it refuses unless forced.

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
| memory file | `tmpfile`, `fmemopen` |

Open files are **reference counted**: descriptors 0 to 2 share one terminal file,
and each stdio stream holds its own reference. The last holder really closes it.
Reads and writes that wait (a terminal, a pipe) wake every 100 ms to check whether
the process was told to stop.

Pages: [kernel-fs](modules/kernel-fs.md), [kernel-file](modules/kernel-file.md).
