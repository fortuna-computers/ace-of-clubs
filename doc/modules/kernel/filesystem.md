# File system

Part of the kernel. See [design.md](../../design.md) for the overview.

- DOS-style drive letters with forward slashes: A: is the SD card's first partition (then B:, C:), and Z: holds the built-in applications in flash. Example: A:/games/tetris. The OS translates drives to ESP-IDF's VFS mount points internally. Each process has its own current drive and directory, inherited from the process that started it.
- The SD card uses FAT through FatFs, which ESP-IDF includes and mounts into its VFS layer.
- Programs use the standard C file functions (fopen, fwrite…), exported by the OS so file access goes through the Fortuna 7 API.

Related: [drivers](drivers.md) (SD card), [syscalls](syscalls.md).

## Open questions

- [ ] Whether internal flash also holds user files.
