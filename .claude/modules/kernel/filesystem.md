# File system

Part of the kernel. See [design.md](../../design.md) for the overview.

Unix-style mount points on ESP-IDF's VFS (`/`, `/sys`, `/sd`, `/sd2`..., `/mq`), FAT through FatFs. As users and programs see it: `doc/user/files.md`, `doc/internals/filesystems.md`, `doc/developer/ace/ace-fs.md`; the header: `doc/internals/modules/kernel-fs.md`.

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
- `fs_mounts()` lists `/sys` first (path order), with slot `FS_SLOT_NONE` and type `ROM`; `fs_sd_mounted()` tells whether the card is mounted (and so already started).
- Format: the MBR is ours (fs_mbr_build), with the partition at sector 8192 (4 MiB, the erase-block boundary SD cards are tuned for; FatFs's own `f_fdisk` would start it at sector 63). Then `f_mkfs` with `FM_FAT32 | FM_SFD` on the partition's window, 2 FATs, data area aligned to 4 MiB.
- `main.c` mounts `/`, then `/sys`, then the card at boot if one is in; a swap is manual (kshell `eject`, swap, `mount`).
- Checked on the board with a 16 GB card (MBR, one FAT32 partition): mount, ls, cat, catb, cd, eject, mount again; writing with kshell mkdir, write, rm, rmdir; `format` (checked by Andre).

## Root directory (`/`)

- `fs_root.c`: a read-only VFS driver at the empty prefix (`ESP_VFS_FLAG_READONLY_FS`, so writes are EROFS). `opendir("/")` takes a snapshot of `fs_mounts()` and lists each mount point as a directory, then the virtual directories registered with `fs_mount_virtual()` (IPC's `/mq`: a VFS driver of the module's own, not a volume, so not in `fs_mounts()`, `df` or `ace_fs_mounts`); `stat("/")` is a directory; any other path that reaches it (`/nope`) is ENOENT. No date (`st_mtime` 0).

## ROM disk (`/sys`)

- Flat and immutable: the files of the `programs/` folder, packed into the firmware at build time. Not FAT and not a flash partition of its own, so it costs only the bytes of its files; its size is the sum of the file sizes.
- Build (`kernel/main/rom.cmake`): globs `programs/` (subfolders ignored; a name over 31 characters, or with `"` or `\`, fails the build), writes a manifest (`name<TAB>path`) and `mkrom.py` packs it into `rom.bin`, rebuilt when the manifest, a source file, a built program or `mkrom.py` changes. `ACE_API_VERSION` is read from `sdk/include/ace.h` for both the image and the kernel (`FS_ROM_KERNEL_API`).
- The kernel maps the `rom` partition at mount (`esp_partition_mmap`: first the header, then `image_size` bytes, kept for the whole run); a read is a `memcpy` from mapped flash, and no RAM holds the files except the file table (`malloc`ed once, 12 bytes a file). `fs_rom_error()` (in `fs.h`) says why a mount was refused.
- `fs_rom_dir.c` (plain C, host-tested in `test/test_fs_rom.c`): lookup by path, clamped reads, total size, and the image reader (`fs_rom_image_header`, `fs_rom_image_files`). `tools/mkrom.py` writes the image (fixture `fs/test/rom_fixture/`).
- `fs_rom.c`: a VFS driver (`esp_vfs_register_fs`, flagged read-only so the VFS refuses writes itself): open/read/pread/lseek/fstat/close, stat/access, opendir/readdir/telldir/seekdir/closedir. 8 open files at once. Files have no date (`st_mtime` 0). `fs_mount_rom()` is called once at boot.
- Only the VFS interface: the loader reads programs through it too and copies them to PSRAM. A direct pointer lookup (running programs in place) would need code sharing (see [loader](loader.md)).
- Flash layout (`kernel/partitions.csv`): `factory` 4 MB (the firmware), `rom` 0xBF0000 (about 12 MB, the image), after nvs and phy_init.

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-04, Paths: Unix-style mount points, no drive letters.** Files are reached through ESP-IDF's VFS with plain libc calls on paths like `/sd/games/tetris`; DOS drive letters are dropped. Why: the VFS already gives mountable path prefixes, so no translation layer is needed.
- **2026-12-04, SD mount names.** The first FAT partition is `/sd`, further FAT partitions `/sd2`, `/sd3`... in table order (empty and non-FAT slots skipped); a card with no MBR is `/sd`. The flash ROM disk will be `/sys`. Why: the usual one-partition card gets the short name.
- **2026-12-04, fs module interface.** `kernel/fs/` with `fs_mount_sd()`, `fs_unmount_sd()`, `fs_format_sd()`, `fs_mounts()`; FatFs gets its own disk-I/O driver on top of `sd.h`, so the SD driver keeps owning the card. Why: small interface; everything else is standard C.
- **2026-12-04, SD mounting.** Mount at boot if a card is in; kshell `mount` / `eject` for a swap; no hot-plug yet. Mounts are read-only for now. Why: simplest; writing comes later. *Now read-write (2026-12-04, Writable SD mounts).*
- **2026-12-04, Format.** kshell `format` erases the whole card after a `y/N` prompt: an MBR with one FAT32 partition at 4 MiB. Why: the standard layout PCs and cameras use; the 4 MiB start matches SD erase blocks.
- **2026-12-04, Writable SD mounts.** Every FAT partition mounts read-write (replaces "read-only for now" in SD mounting); no `mount -w` opt-in. Why: simplest, `fs.h` unchanged.
- **2026-12-04, ROM disk interface.** VFS only (plain libc on `/sys/...`); a direct pointer lookup waits for the ELF loader. Code lives in the fs module (`fs_rom.c`), with `fs_mount_rom()` in `fs.h`, and `fs_mounts()` lists `/sys`. Why: one place to ask what is mounted; no interface without a present need.
- **2026-12-04, Eject with files open.** `fs_unmount_sd(bool force)` returns `esp_err_t`: with files open it refuses (`ESP_ERR_INVALID_STATE`; `fs_sd_open_files()` says how many); `force` closes them first (FatFs flushes; stdio buffers are lost), kshell `eject -f`. Open fds are read from `esp_vfs_dump_fds()`. Why: no silent data loss, but a way out when a program can't close its files.
- **2026-12-04, Free space.** `fs_mount_t.free` (bytes, 0 for /sys), filled by `fs_mounts()`; kshell `mount` shows a Free column. Why: one place for mount facts; no new command.
- **2026-12-04, kshell cp and mv.** `cp FILE NEWFILE`, `mv PATH NEWPATH`: the target is the full new path (no copying into a directory, no `-r`); an existing target asks `Replace ...? (y/N)`; `mv` stays on one volume. No `stat`/`touch` for now. Why: minimal; asking protects files more than Unix does.
- **2026-12-04, Root directory.** fs registers a read-only VFS driver at the empty prefix (`fs_mount_root()`, at boot before `/sys`): `/` lists the mount points, other unclaimed paths are ENOENT. Why: programs can `opendir("/")`; kshell loses its special case.
- **2026-12-04, UTF-8 file names.** `CONFIG_FATFS_API_ENCODING_UTF_8`: path and `readdir()` bytes are UTF-8 (was code page 437). Why: matches PCs, the terminal and C source; the graphics card's font will need UTF-8 or a placeholder.
- **2026-12-04, FatFs file locks.** `CONFIG_FATFS_FS_LOCK=24` (80 since 2026-12-06). Why: a second open of a file being written fails instead of corrupting the volume (the file module now shares one open between a writer and its readers: 2026-12-06 fix-up).
- **2026-12-05, SD names stay tied to partition slots.** Slot 2 is `/sd2` even if slot 1 fails to mount. Why: a path always means the same partition.
- **2026-12-05, `eject` counts open files by parsing `esp_vfs_dump_fds()`.** Not our own counter. Why: ESP-IDF's fd table is the one source of truth; a second count could drift. Revisit with per-process fd tables (2.3).
- **2026-12-05, ROM file names.** At most 31 characters, no `"` or `\`; a bad name fails the build. Why: fails at build time, never at run time.
- **2026-12-05, Unix metadata FAT lacks.** `chmod`, `chown`, `lchown` succeed doing nothing on a file that exists (as Linux's vfat with `quiet`); `umask` always 022; `symlink`, `mknod` fail with `EPERM`. Why: `cp -p`/`-a` count a failed chown/chmod as an error, and `mv` across volumes then keeps the source.
- **2026-12-05, Made-up inode numbers.** `stat` sets `st_dev` to a hash (FNV-1a) of the mount point and `st_ino` to a hash of the absolute path. Why: tree walks (`recurse.c`) skip a directory whose (dev, ino) they've seen, and FAT has no inodes (all were 0). A collision is possible but very unlikely.
- **2026-12-05, `rename` replaces the target.** As POSIX: a file replaces a file, a directory an empty directory (FatFs refuses any existing name). The target is removed first, so it is not atomic. Lives in `proc_files.c` (`proc_rename`).
- **2026-12-06, The ROM disk is mounted at `/sys`.** Renamed from `/rom` (PATH, `/sys/etc/system.conf`, `/sys/lualib`, the docs). Internal names stay (`fs_rom*`, `rom.cmake`, "ROM disk", the config layer label `rom`). Andre's choice.
- **2026-12-14, ROM disk in its own partition (16.6).** `/sys` is an image in the `rom` flash partition (DECISIONS "Flash layout (16.6)"), written by the build (`kernel/tools/mkrom.py`, Python, no new dependency) and mapped by the kernel at mount (`esp_partition_mmap`, reads stay zero-copy); `make flash` writes it with the app, and ESP-IDF's fast reflash skips the unchanged one. Own minimal format: header (magic, format version, `ACE_API_VERSION`, count, size, build time), sorted table of name/data offsets and sizes, names, data (layout in `doc/internals/filesystems.md`). A wrong magic, format or API version **refuses the mount** (the reason on the terminal, then kshell, since `/sys/init` is missing). Why: the 41 s kernel link copied 5 MB of `/sys` on every build, and a program-only change reflashed the app; the loader's symbol check misses struct layout changes, so a kernel and image from different builds must not meet. Andre's picks (4+12 MB, own format, refuse on mismatch).
- **2026-12-15, Executable bit (16.7).** Unix execute-bit behavior on FAT: FAT's **System attribute (0x04)** marks a file executable, and FAT's read-only bit is the write bit. `stat` shows `0755/0644/0555/0444` (folders `0777`); `chmod` with any of `0111` sets the System bit and any of `0222` clears read-only (folders: no-op; `/sys`: `EROFS`); `open(O_CREAT, mode)` sets the System bit from `mode & ~022`; `access(X_OK)` follows the bit. Spawning a file without it fails with `EACCES` (sh: exit 126, a hint to `chmod +x`); sh's lookup skips non-executable files. `/sys` files are executable when they are ELF or start with `#!`. The kernel's spawn runs `#!interp [arg]` scripts (Linux rules, one argument, no nesting). `httpd` uploads mark ELF and `#!` files; no migration for files already on the card (they need `chmod +x`). Why: the System bit is a standard attribute every OS and fsck keeps (Samba's "map system" does the same), costs no I/O (the directory entry is already read) and FatFs's `f_chmod` sets it; the reserved bits 0x40/0x80 and NTRes need FatFs patches and get cleared by other tools, the Archive bit is set on every new file, and content sniffing can't do `chmod -x`. `#!` in the kernel so every launcher (sh, Files, IDE, `system()`) gets it. Andre's picks; plans `exec-bit.md`, `shebang.md`, `exec-bit-programs.md`.

## Open questions

- [ ] Whether internal flash also holds user files.
- [ ] Automatic mount/unmount on card detect.
