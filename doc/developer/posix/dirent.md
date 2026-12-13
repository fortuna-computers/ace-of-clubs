# dirent.h

Reading directories.

## Functions

**Supported:** `opendir`, `readdir`, `closedir`, `fdopendir`

**Not supported:** `rewinddir`, `seekdir`, `telldir`, `scandir`, `readdir_r`, `alphasort`

## Different from POSIX

- `opendir` reads the whole listing at once into the process's tracked memory (a snapshot); `closedir` frees it.
- FAT has no `.` and `..` entries, so they are not listed.
- The root `/` lists the mounted volumes.
