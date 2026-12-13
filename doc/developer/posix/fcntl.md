# fcntl.h

Opening files and changing a descriptor's flags.

## Functions

**Supported:** `open`, `creat`, `openat`, `fcntl`

## Different from POSIX

- Relative paths start at the process's current directory.
- Opening a directory read-only gives a **directory descriptor** that only holds its path: use it with `openat`, `fstatat`, `unlinkat`, `faccessat` and `fdopendir` (`AT_FDCWD` works too).
- A file can have one writer and any number of readers at once; a second writer gets `EACCES`.
- `fcntl` supports `F_DUPFD`, `F_GETFD`/`F_SETFD` (`FD_CLOEXEC` is not kept: no `exec`) and `F_GETFL`/`F_SETFL` (`O_NONBLOCK`). Other commands fail.
- No file locks and no permission bits: the `mode` argument is ignored.
