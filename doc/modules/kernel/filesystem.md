# File system

Part of the kernel. See [design.md](../../design.md) for the overview.

- Unix-style paths on ESP-IDF's VFS: every top-level name is a mount point. The SD card's first FAT partition is `/sd`, further FAT partitions `/sd2`, `/sd3`... (partition-table order, non-FAT slots skipped); a card with no partition table is one volume, `/sd`. The built-in applications in flash will be a read-only ROM disk at `/rom`. Example: `/sd/games/tetris`. Each process has its own current directory, inherited from the process that started it (the VFS has none: the kernel resolves relative paths before calling it).
- FAT through FatFs, which ESP-IDF includes and connects to the VFS.
- Programs use the standard C file functions (fopen, fwrite…), exported by the OS so file access goes through the Ace of Clubs API.

Related: [drivers](drivers.md) (SD card), [syscalls](syscalls.md), [kshell](kshell.md) (file commands).

## How the VFS works

newlib turns `fopen`, `read`, `opendir`... into calls to ESP-IDF's `vfs` component, which keeps a table of registered filesystems (at most `CONFIG_VFS_MAX_COUNT`, 8): each is a path prefix (at most 15 characters) plus a set of functions. A path goes to the entry with the longest prefix that matches whole components (`/sd` matches `/sd/x`, not `/sdx`), and that entry gets the rest of the path. Nothing owns `/` (an empty prefix `""` could be registered as a catch-all root later), and there is no current directory.

## Implementation (`src/kernel/fs/`)

- Interface in `src/kernel/fs.h`: `fs_mount_sd()` (start the card, mount every FAT partition), `fs_unmount_sd()`, `fs_format_sd()` (new MBR, one FAT32 partition; does not mount), `fs_mounts()` (path, slot, FAT type, size, read-only), `fs_partitions()` (the card's partition table: slot, type byte, start, sectors, and why a slot is not mounted). After mounting, everything is plain libc.
- `fs_mbr.c` (plain C, host-tested in `test/`): finds the FAT volumes in sector 0 (MBR, or a FAT boot sector for a card with no MBR) and builds a new MBR. FAT types: 01, 04, 06, 0B, 0C, 0E. exFAT is off in ESP-IDF's FatFs, and GPT disks are not read.
- `fs_disk.c`: FatFs disk I/O on top of `sd.h`. Each FatFs drive is a window of the card (one partition), so FatFs never looks for partitions itself and ESP-IDF's `VolToPart` table stays untouched. A read-only window reports itself write-protected; FatFs then refuses all writes.
- `fs.c`: one FatFs drive and one VFS entry (`esp_vfs_fat_register`, 4 open files) per partition. Names go to FAT partitions in table order, so a partition that fails to mount leaves its name unused rather than renaming the next one.
- Mounts are read-only for now. `CONFIG_FATFS_VOLUME_COUNT=4` (one per MBR slot); `/rom` will need one more.
- Format: the MBR is ours (fs_mbr_build), with the partition at sector 8192 (4 MiB, the erase-block boundary SD cards are tuned for; FatFs's own `f_fdisk` would start it at sector 63). Then `f_mkfs` with `FM_FAT32 | FM_SFD` on the partition's window, 2 FATs, data area aligned to 4 MiB.
- `main.c` mounts the card at boot if one is in; a swap is manual (kshell `eject`, swap, `mount`).
- Checked on the board with a 16 GB card (MBR, one FAT32 partition): mount, ls, cat, catb, cd, eject, mount again. `format` is not yet checked on the board.

## Open questions

- [ ] Whether internal flash also holds user files.
- [ ] Writing files (mounts are read-only for now).
- [ ] Automatic mount/unmount on card detect.
