# sys/stat.h

File status, directories and the calls that change them. The file systems are FAT (and the read-only ROM disk): there are no owners or links, and of the permission bits only two are kept: execute and write (see below).

## Functions

**Supported:** `stat`, `lstat`, `fstat`, `fstatat`, `mkdir`, `rmdir`, `unlink`, `creat`, `utimensat`, `readlink`, `umask`, `chmod`, `fchmodat`, `chown`, `lchown`, `symlink`, `mknod`

**Not supported:** `mkfifo`, `link`, `fchmod`, `futimens`, `utime` (`fsync` is in [unistd.h](unistd.md))

## Different from POSIX

- `lstat` is the same as `stat`. `st_dev` and `st_ino` are made up from the path (FAT has no inodes). `st_blocks` is the size in 512-byte units, not the clusters used.
- `fstat` works on files, terminals (`S_IFCHR`) and pipes (`S_IFIFO`).
- A file's mode is `0755`, `0644`, `0555` or `0444`; folders are `0777`. On the SD card the execute bit is FAT's System attribute and the write bits are FAT's read-only attribute cleared; on `/sys` a file is executable when it is an ELF file or starts with `#!`.
- `chmod` and `fchmodat` keep two bits: any of `0111` makes the file executable, any of `0222` writable. On a folder they succeed and change nothing; on `/sys` they fail with `EROFS`. `fchmodat`'s `AT_SYMLINK_NOFOLLOW` changes nothing.
- `open` with `O_CREAT` makes a new file executable when the mode has an execute bit (after the 022 mask): `cp` keeps a program runnable. A new file is always writable, whatever the mode.
- `chown` and `lchown` succeed and do nothing; `umask` always returns 022.
- `symlink` and `mknod` fail with `EPERM`; `readlink` fails with `EINVAL`.
- `unlink` of a directory gives `EISDIR`; `rmdir` gives `ENOTEMPTY` or `ENOTDIR`.
- `utimensat` sets the modification time only (`UTIME_NOW` and `UTIME_OMIT` work as on Linux).
- `stat` on `/` and on mount points reports a directory with little else filled in.
