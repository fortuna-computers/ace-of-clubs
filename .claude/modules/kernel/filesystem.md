# File system

Part of the kernel. See [design.md](../../design.md) for the overview.

- Unix-style paths on ESP-IDF's VFS: every top-level name is a mount point, and `/` is a read-only directory listing them. The SD card's first FAT partition is `/sd`, further FAT partitions `/sd2`, `/sd3`... (partition-table order, non-FAT slots skipped); a card with no partition table is one volume, `/sd`. The built-in applications live in a read-only ROM disk at `/rom`, built into the firmware (see below). Example: `/sd/games/tetris`. Each process has its own current directory, inherited from the process that started it (the VFS has none: the kernel resolves relative paths before calling it; see [files](files.md)).
- FAT through FatFs, which ESP-IDF includes and connects to the VFS.
- Programs use the standard C file functions (fopen, fwrite…), exported by the OS so file access goes through the Ace of Clubs API.

Related: [drivers](drivers.md) (SD card), [syscalls](syscalls.md), [kshell](kshell.md) (file commands).

## How the VFS works

newlib turns `fopen`, `read`, `opendir`... into calls to ESP-IDF's `vfs` component, which keeps a table of registered filesystems (at most `CONFIG_VFS_MAX_COUNT`, 8): each is a path prefix (at most 15 characters) plus a set of functions. A path goes to the entry with the longest prefix that matches whole components (`/sd` matches `/sd/x`, not `/sdx`), and that entry gets the rest of the path. An entry with the empty prefix `""` gets every path no other entry claims: fs registers the root directory there. There is no current directory.

## Implementation (`kernel/fs/`)

- Interface in `kernel/fs.h`: `fs_mount_root()`, `fs_mount_rom()`, `fs_mount_sd()` (start the card, mount every FAT partition), `fs_unmount_sd(force)`, `fs_sd_open_files()`, `fs_format_sd()` (new MBR, one FAT32 partition; does not mount), `fs_mounts()` (path, slot, FAT type, size, free bytes, read-only flag), `fs_partitions()` (the card's partition table: slot, type byte, start, sectors, and why a slot is not mounted). After mounting, everything is plain libc.
- `fs_mbr.c` (plain C, host-tested in `test/`): finds the FAT volumes in sector 0 (MBR, or a FAT boot sector for a card with no MBR) and builds a new MBR. FAT types: 01, 04, 06, 0B, 0C, 0E. exFAT is off in ESP-IDF's FatFs, and GPT disks are not read.
- `fs_disk.c`: FatFs disk I/O on top of `sd.h`. Each FatFs drive is a window of the card (one partition), so FatFs never looks for partitions itself and ESP-IDF's `VolToPart` table stays untouched. A read-only window reports itself write-protected; FatFs then refuses all writes.
- `fs.c`: one FatFs drive and one VFS entry (`esp_vfs_fat_register`, 16 open files) per partition. Names go to FAT partitions in table order, so a partition that fails to mount leaves its name unused rather than renaming the next one.
- SD mounts are read-write. `CONFIG_FATFS_VOLUME_COUNT=4` (one per MBR slot).
- File locks on (`CONFIG_FATFS_FS_LOCK=80`: 4 partitions × 16 files, plus open directories, over all volumes). Removing/renaming an open file fails instead of corrupting the volume. FatFs also refuses a second open of a file open for writing; the file module avoids that by sharing one VFS fd among all opens of a path ([files](files.md) "VFS file"), so one writer and any number of readers work; a second writer gets `EACCES`.
- Names are UTF-8 (`CONFIG_FATFS_API_ENCODING_UTF_8`): FAT keeps long names as UTF-16, and FatFs converts them to UTF-8 paths and `readdir()` names, like PCs and the terminal.
- Free space: `fs_mounts()` asks `esp_vfs_fat_info()` per FAT mount. FatFs trusts the FAT32 FSInfo sector (`CONFIG_FATFS_DONT_TRUST_FREE_CLUSTER_CNT=0`), so this is quick; FAT12/16, or a bad FSInfo, scan the FAT once, then FatFs keeps the count.
- Unmounting with files open: the VFS keeps its fd table private, so `fs_sd_open_files()` reads it from the public `esp_vfs_dump_fds()`, printed into a memory buffer (`fmemopen`), and counts each mount's lines (`fs_fds.c`, host-tested in `test/test_fs_fds.c`). Open directories have no VFS fd and are not seen. `fs_unmount_sd(false)` refuses with `ESP_ERR_INVALID_STATE`; `fs_unmount_sd(true)` `close()`s each fd first, so FatFs writes its buffers and the directory entry; a `FILE`'s own stdio buffer is lost, and the owner's handle is stale (its fd number can be reused). When a process ends, the kernel closes the streams and fds it left open ([files](files.md)). `fs_format_sd()` forces: the card is erased anyway.
- `fs_mounts()` lists `/rom` first (path order), with slot `FS_SLOT_NONE` and type `ROM`; `fs_sd_mounted()` tells whether the card is mounted (and so already started).
- Format: the MBR is ours (fs_mbr_build), with the partition at sector 8192 (4 MiB, the erase-block boundary SD cards are tuned for; FatFs's own `f_fdisk` would start it at sector 63). Then `f_mkfs` with `FM_FAT32 | FM_SFD` on the partition's window, 2 FATs, data area aligned to 4 MiB.
- `main.c` mounts `/`, then `/rom`, then the card at boot if one is in; a swap is manual (kshell `eject`, swap, `mount`).
- Checked on the board with a 16 GB card (MBR, one FAT32 partition): mount, ls, cat, catb, cd, eject, mount again; writing with kshell mkdir, write, rm, rmdir; `format` (checked by Andre).

## Root directory (`/`)

- `fs_root.c`: a read-only VFS driver at the empty prefix (`ESP_VFS_FLAG_READONLY_FS`, so writes are EROFS). `opendir("/")` takes a snapshot of `fs_mounts()` and lists each mount point as a directory, then the virtual directories registered with `fs_mount_virtual()` (IPC's `/mq`: a VFS driver of the module's own, not a volume, so not in `fs_mounts()`, `df` or `ace_fs_mounts`); `stat("/")` is a directory; any other path that reaches it (`/nope`) is ENOENT. No date (`st_mtime` 0).

## ROM disk (`/rom`)

- Flat and immutable: the files of the `programs/` folder, packed into the firmware at build time. Not FAT and not a flash partition of its own, so it costs only the bytes of its files; its size is the sum of the file sizes.
- Build (`kernel/main/CMakeLists.txt`): globs `programs/` (subfolders ignored; a name over 31 characters, or with `"` or `\`, fails the build) and generates `fs_rom_files.c`: one `const` array per file, filled with C23 `#embed`, and the table `fs_rom_files[]` `{name, data, size}` in name order. Sizes come from `sizeof`, and the compiler's dependency output tracks the embedded files, so editing a file rebuilds it.
- `const` data stays in flash: the MMU maps the firmware's read-only data segment (DROM) at `0x3C000000+`, so a read is a `memcpy` from flash through the cache, and no RAM holds the files.
- `fs_rom_dir.c` (plain C, host-tested in `test/test_fs_rom.c`): lookup by path, clamped reads, total size.
- `fs_rom.c`: a VFS driver (`esp_vfs_register_fs`, flagged read-only so the VFS refuses writes itself): open/read/pread/lseek/fstat/close, stat/access, opendir/readdir/telldir/seekdir/closedir. 8 open files at once. Files have no date (`st_mtime` 0). `fs_mount_rom()` is called once at boot.
- Only the VFS interface: the loader reads programs through it too and copies them to PSRAM. A direct pointer lookup (running programs in place) would need code sharing (see [loader](loader.md)).
- Flash layout (`kernel/partitions.csv`): the firmware partition (`factory`) takes all the flash after nvs and phy_init, about 16 MB, so `/rom` can grow without a layout change.

## Open questions

- [ ] Whether internal flash also holds user files.
- [ ] Automatic mount/unmount on card detect.
