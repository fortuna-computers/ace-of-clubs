# coreutils (sbase)

Small POSIX tools ported from suckless sbase (DECISIONS 2026-12-05), each its own ELF in `/rom`. Roadmap: task 3.3.

## ABI audit (task 2.5)

Done against sbase `c546c3a` (2026-05-25), for the 3.3 tools plus `libutil` and `libutf`.
Method: every file compiled with our cross compiler and newlib headers (sbase's own `CPPFLAGS`), then
`nm -u` per tool, following the `libutil` functions each tool calls, minus what `symbols.txt` exports.
sbase has every tool on the 3.3 list, `which` included.

Need nothing new: `cat`, `cmp`, `echo`, `false`, `tr`, `true`, `wc`.

### Missing calls per tool

| Tool | Missing |
|---|---|
| basename | basename |
| cp | access basename chmod chown closedir creat fstatat lchown mkdir mknod opendir readdir readlink stat symlink unlink utimensat |
| cut | getline |
| date | clock_settime setenv strtoll |
| dirname | dirname |
| du | closedir fdopendir fstatat openat readdir strndup strtoll tsearch |
| env | _exit environ execvp putenv unsetenv |
| find | _exit basename closedir environ execvp fnmatch fork getgrgid getgrnam getpwnam getpwuid lstat opendir readdir stat strndup sysconf umask waitpid |
| grep | fmemopen getline regcomp regerror regexec strcasecmp strncasecmp strndup |
| head | getline strtoll |
| ls | closedir getgrgid getpwuid lstat opendir readdir readlink stat strndup |
| mkdir | mkdir stat umask |
| mv | access basename chmod chown closedir creat faccessat fdopendir fstatat lchown mkdir mknod openat opendir readdir readlink stat strndup symlink unlink unlinkat utimensat |
| od | strndup |
| printenv | environ |
| printf | strndup strtoll |
| pwd | stat |
| rm | closedir faccessat fdopendir fstatat openat readdir stat strndup unlinkat |
| rmdir | dirname rmdir |
| sed | fmemopen getline regcomp regerror regexec regfree strndup |
| seq | strtoll |
| sleep | strtoll |
| sort | getline strndup |
| strings | strndup strtoll |
| tail | fstat strndup strtoll |
| tee | strndup |
| test | faccessat lstat stat strtoll |
| touch | futimens stat strptime strtoll utimensat |
| uniq | getline strndup strtoll |
| which | faccessat fstatat strndup |
| xargs | _exit execvp fork strndup strtoll sysconf waitpid |

Most used: strndup (16 tools), strtoll (12), stat (9), opendir/readdir/closedir (6), getline (6),
fstatat (5), faccessat (4), basename (4).

### Groups

1. **Files and directories (kernel, take paths):** `stat`, `lstat`, `fstat`, `mkdir`, `rmdir`, `unlink`,
   `access`, `opendir`/`readdir`/`closedir`, `readlink`. Must be the kernel's (relative paths, and a
   `DIR` is a resource the process must own; see the warning in `symbols.txt`).
2. **The `*at` family (directory fds):** `openat`, `fstatat`, `faccessat`, `unlinkat`, `fdopendir`.
   `libutil/recurse.c` and `libutil/rm.c` walk trees with them, so `rm -r`, `cp -r`, `mv` across
   volumes, `du`, `find` (via recurse), `which` and `test` need them. Either the kernel gets
   directory fds (a fourth file kind) or the port rewrites those two files to work on paths.
3. **Unix metadata FAT doesn't have:** `chmod`, `chown`, `lchown`, `umask`, `symlink`, `mknod`, `creat`.
   Mostly reached only for special cases (`cp -p`, device files, links). Candidates for stubs that
   fail with `ENOSYS`/`EPERM`, or succeed doing nothing (`umask`).
   `utimensat`/`futimens` (`touch`, `cp -p`) can be real: FAT keeps a modification time.
4. **Users and groups:** `getpwuid`, `getgrgid`, `getpwnam`, `getgrnam` (`ls -l`, `find -user`).
   A single-user system: stubs returning NULL (ls then prints numbers).
5. **Processes:** `fork` (`find -exec`, `xargs`), `execvp` (`env CMD`), `waitpid`, `_exit`, `sysconf`.
   Wait for the program-facing spawn (3.2.1); the ports replace fork/exec with spawn.
6. **Environment:** `environ`, `setenv`, `putenv`, `unsetenv` (`env`, `printenv`, `find`, `date -u`). Task 3.1.
7. **Time:** `clock_settime` (`date -s`); `strptime` (`touch -d`). Setting the clock stays with `clock`
   (3.3.26), so `date -s` can fail.
8. **Pure libc, in newlib:** `strtoll`, `strcasecmp`, `strncasecmp`, `fnmatch`, `strptime`, `regcomp`/
   `regexec`/`regerror`/`regfree`, `fmemopen`, `tsearch`, `strndup`, `getline` (newlib only has
   `__getline`). Not in newlib: `basename`, `dirname` (only `__gnu_basename`), `sysconf`.
9. **No export needed:** libgcc's soft-float and 64-bit division helpers (`__muldf3`, `__divdi3`...)
   used by `ls -h`, `du -h`, `seq`, `sort -n`, `find`; programs link their own libgcc copy.

### Found problems

- **Hidden allocations escape tracking.** newlib functions that allocate inside (`strndup`, `getline`,
  `regcomp`, `fmemopen`, `tsearch`, `setenv`) call newlib's internal `_malloc_r`, not our tracked
  `malloc`, so their memory would outlive the process. Each needs a kernel version (like
  `strdup → proc_strdup`) or its source compiled into the program so it calls the exported `malloc`.
- **Header gaps in newlib** (for the 3.3.1 compat header): `getline`/`getdelim` not declared,
  `SSIZE_MAX`, `_POSIX_ARG_MAX`, `UTIME_NOW`/`UTIME_OMIT` missing, no `<sys/sysmacros.h>`
  (`major`/`minor`, `ls`), `struct tm` has no `tm_gmtoff`/`tm_zone` (`touch` needs a patch).

### Where the calls get added

No batch of exports: each 3.3 task lists the calls its tool needs and exports them when the tool is ported
(DECISIONS 2026-12-05). Open choices left for those tasks: directory fds vs. a path-based rewrite of
`recurse.c`/`rm.c` (group 2, at 3.3.9), and how hidden allocations get tracked (at 3.3.1).
