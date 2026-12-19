# stdlib.h

General utilities: memory, conversions, sorting, random numbers, the environment and
process exit.

## Functions

**Supported:** `exit`, `malloc`, `calloc`, `realloc`, `free`, `atoi`, `atol`, `atof`, `strtol`, `strtoll`, `strtoul`, `strtod`, `abs`, `labs`, `qsort`, `qsort_r`, `realpath`, `bsearch`, `rand`, `srand`, `abort`, `getenv`, `setenv`, `unsetenv`, `putenv`, `system`, `environ`

**Not supported:** `atexit`, `atof`, `strtof`, `strtold`, `strtoull`, `atoll`, `div`, `ldiv`, `llabs`, `rand_r`, `random`, `drand48`, `mkstemp`, `_exit`, `quick_exit`, `getenv_s`

## Different from POSIX

- `qsort_r` is the GNU form: `qsort_r(base, n, size, cmp, arg)` with `cmp(a, b, arg)`. Define `_GNU_SOURCE` before including `<stdlib.h>`: without it newlib's header picks the BSD order (`arg` before `cmp`), which is not exported, and the program fails to load with "symbol not found".
- `realpath(path, resolved)` folds `.` and `..` against the current directory and fails with `ENOENT` if the file does not exist (FAT has no symbolic links). With a null `resolved` it allocates the result with `malloc`; otherwise `resolved` needs `PATH_MAX` bytes.
- `exit` and returning from `main` end only this process (no `atexit` handlers).
- `abort` ends the process with exit code 134.
- `malloc`, `calloc` and `realloc` allocate in PSRAM and the block belongs to the process: all are freed when it ends. `free` of a pointer the process does not own ends it with 134. Use `ace_malloc_fast()` (see [ace.h](../ace/ace.md)) for internal RAM.
- The environment is the process's own, copied from its parent when it started. `environ` points at it. `putenv` copies its string; `getenv` results stay valid until that name changes.
- `system(cmd)` runs `/sys/sh/sh -c cmd` in the caller's process group, so Ctrl-C stops the caller too. `system(NULL)` is true.
