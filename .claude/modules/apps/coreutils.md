# coreutils (sbase)

Small POSIX tools ported from suckless sbase (DECISIONS 2026-12-05), each its own ELF in `/sys`. Roadmap: task 3.3.

## ABI audit (task 2.5)

Done against sbase `c546c3a` (2026-05-25), for the 3.3 tools plus `libutil` and `libutf`.
Method: every file compiled with our cross compiler and newlib headers (sbase's own `CPPFLAGS`), then
`nm -u` per tool, following the `libutil` functions each tool calls, minus what `symbols.txt` exports.
sbase has every tool on the 3.3 list, `which` included.

Need nothing new: `cat`, `cmp`, `echo`, `false`, `tr`, `true`, `wc`.

### Patches to sbase

`programs/sbase/` is upstream, unchanged, except: `ls.c` colors (directories bold blue, links cyan) when stdout is a terminal and `NO_COLOR` is unset; `env.c`, `find.c`, `xargs.c` spawn with `posix_spawnp` instead of `fork`+`execvp` (`env -i` empties the environment with `unsetenv`); `touch.c` drops the `tm_gmtoff` shift (no time zones) and sets a new file's time by name (no `futimens`); `od.c` skips the size digit in `-t x1` (upstream bug: any `-t` with a size failed). Every change is marked `ACE PATCH`. `grep -rn "ACE PATCH" programs/sbase` lists them.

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

## Build and port (task 3.3.1)

- Sources: `programs/sbase/` is sbase `c546c3a` copied unchanged (tools, headers, `libutil/`, `libutf/`, `LICENSE`; no man pages, tests or `bc`). Our code is in `programs/sbase-port/` (`ace_compat.h`, `ace_compat.c`, `include/sys/sysmacros.h`, `exports.map`, host test).
- Build (`kernel/main/rom.cmake`): `libsbase.a` is built once (libutil, libutf, `ace_compat.c`); each name in `sbase_tools` becomes the ELF `/sys/<name>` = `<name>.c` + the archive, so a tool carries only the library members it uses. `exports.map` makes only `main` visible: without it a shared object exports every global and `--gc-sections` keeps all of libutil (58 KB per tool instead of 1-4 KB). Compiled as `gnu11` with warnings off (upstream is not clean under `-Wextra`). `check_program.cmake` still fails the build on a call missing from `symbols.txt`.
- `ace_compat.h` is forced into every sbase file (`-include`). It fills the header gaps and declares `getline`, `getdelim`, `strndup`.
- Hidden allocations: `strndup`, `getline`, `getdelim` are rewritten in `ace_compat.c` on `malloc`/`realloc` (the program's tracked ones; `-Bsymbolic` binds the tool's calls to them). Done with the tools that need them (3.3.12-3.3.36): `regcomp` (musl's, below), `fmemopen` (kernel memory file), `tsearch` (`ace_compat.c`). `setenv` is the kernel's already.
- Checked: every sbase tool compiles with these flags (`-fsyntax-only`); `echo`, `true`, `cat` were built, run from `sh` on the board (args, `$?`, pipe `echo | cat`) and removed from the list again, as their tasks are 3.3.2-3.3.4. Not checked: `struct tm` has no `tm_gmtoff`/`tm_zone` (`touch` compiles but needs a patch when ported).

### Where the calls get added

No batch of exports: each 3.3 task lists the calls its tool needs and exports them when the tool is ported
(DECISIONS 2026-12-05). Group 2 was settled at 3.3.9: the kernel has directory fds (DECISIONS 2026-12-05, `.claude/modules/kernel/files.md`).

## Tools done

- 3.3.2-3.3.5: `echo`, `true`, `false`, `cat` (no new exports) and `ls`. For `ls`: `opendir`/`readdir`/`closedir` (`kernel/proc/proc_dir.c`: the DIR is one tracked block holding the listing, so nothing leaks past the process and the `symbols.txt` warning is met), `lstat` (= `stat`), `readlink` (EINVAL), `getpwuid`/`getgrgid` (NULL). Not provided: `.` and `..` entries (FAT/VFS give none, so `ls -a` equals `ls`).
- Port fixes found on the way: (1) `rom.cmake` never put `ace_compat.o` in `libsbase.a` (`IN LISTS` with a quoted path); (2) `libutil/eprintf.c` is replaced by `ace_compat.c` because newlib's stream flush resets `errno`, so upstream's closing `perror(NULL)` printed "Success"; (3) `--version-script` made `--gc-sections` drop `program_rodata_align`, so `.rodata` was unaligned again and `echo` crashed (LoadStoreError); the link now has `-u program_rodata_align`.
- Not tested: `ls` on a directory with hundreds of entries (the listing needs RAM in PSRAM).
- 3.3.6-3.3.11: `pwd` (no new exports), `mkdir`, `rmdir`, `rm`, `cp`, `mv`. Kernel: directory fds and the `*at` calls (`openat`, `fstatat`, `faccessat`, `unlinkat`, `fdopendir`), `mkdir`, `rmdir`, `unlink`, `creat`, `utimensat` (real, mtime only), stubs `umask`, `chmod`, `chown`, `lchown` (succeed), `symlink`, `mknod` (EPERM); `stat` makes up `st_dev`/`st_ino`; `rename` replaces its target (`kernel/proc/proc_paths.c`, `proc_files.c`, `proc_dir.c`). Port: `basename`/`dirname` in `ace_compat.c` (host-tested); `PATH_MAX` 256; sbase tools may set `program_stack_size_<tool>` like other programs.
- Found on the way: `ls -R` overflowed its 8 KB stack at 3 levels (crashed the chip): sbase keeps `PATH_MAX` buffers per level. Now `PATH_MAX` is 256 and the tree walkers have stacks for the deepest possible tree (OPEN_QUESTIONS).
- Not checked: `mv` to another writable volume (the card has one partition; to `/sys` the copy fails with EROFS and the source stays, as it should); `rm -r` deeper than about 29 levels fails (fd limit: 32 fds since 17.15e).
- 3.3.12-3.3.36: `touch`, `head`, `tail`, `wc`, `grep`, `sed`, `sort`, `uniq`, `cut`, `tr`, `tee`, `od`, `cmp`, `basename`, `dirname`, `date`, `sleep`, `printf`, `test` (and `[`, a second ROM name for the same bytes), `env`, `printenv`, `which`, `find`, `xargs`, `du`, `seq`, `strings`. Ported together (DECISIONS 2026-12-05 entries for each choice):
  - Kernel exports: `strtoll`, `strnlen`, `strcasecmp`, `strncasecmp`, `fnmatch` (newlib, pure); `fstat` (`file_stat`), `fmemopen` (memory file), `clock_settime` (`clock_set`), `sysconf` (`_SC_ARG_MAX`, `_SC_OPEN_MAX`), `getpwnam`/`getgrnam` (NULL); `sleep`/`usleep` now killable; `st_blocks` filled for `du`; wide-character functions for the regex.
  - Port: musl 1.2.5 regex in `programs/sbase-port/musl/` (unchanged files + three shims, `README-ace`); compiled into `libsbase.a` with `-Dhidden= -DCHARCLASS_NAME_MAX=14`; its `regex.h` is first on the include path, so `regex_t` is musl's everywhere in sbase. `grep` 38 KB and `sed` 58 KB with it. `tsearch` (unbalanced tree, `du` only) and `strptime` (fixed widths, `touch` only) in `ace_compat.c`, host-tested.
  - Build: `check_program.cmake` ran `nm -u` on the stripped ELF, which has no regular symbol table: it found nothing and passed. Every program had gone unchecked since stripping started; now `nm -D -u`. All programs pass.
  - Not supported by sbase (left as is): GNU `od -t x1z` (use `od -A x -t x1 -t c`; task 3.3.23's hexdump), `test -a`/`-o`, `od -c`.
  - Not checked: `xargs -P` (parallel), `tail -f` noticing a file that grows (no second writer in tests), `sort` of a file bigger than PSRAM allows.

## gzip and zlib (task 3.15a)

`gzip` and `gunzip` (docs: `doc/user/apps/posix/gzip.md`, `doc/developer/zlib.md`). `gunzip` is a folder with one line that defines `GZ_DECOMPRESS` and includes gzip's source (the smaller change to `rom.cmake`, which builds one program per folder; `program_depends_gunzip` rebuilds it). zlib is `sdk/zlib/`; the SDK defines `HAVE_UNISTD_H`/`HAVE_STDARG_H` for it. `gzdopen` is given a `dup` of the fd, since `gzclose` closes it. Stack peak measured 3 KB: no `program_stack_size`.

Code map:
- `sdk/zlib/` (upstream, unchanged; `README.ace`), `sdk/zlib/test/test_zlib.c` (host test, `make test`)
- `programs/sh/gzip/gzip.c` (both tools), `programs/sh/gunzip/gunzip.c` (the wrapper)
- `programs/tests/hello.txt.gz` (made by GNU gzip), `test/board/gzip.t`
- `programs/sh/ps/` (`ps.c`, `ps_format.c` + host test `test/test_ps.c`), `kill` from `programs/sbase/kill.c`; board checks at the end of `test/board/sbase.t`

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-05, coreutils from sbase.** coreutils (3.3) are ported from suckless sbase (MIT), one tool at a time, each its own ELF; gaps borrowed from OpenBSD. Why: separate small POSIX programs suit a loader with no code sharing (a multi-call binary like BusyBox or Toybox would load whole for each command); permissive license; readable code.
- **2026-12-05, sbase layout.** sbase is copied unchanged into `programs/sbase/`; port code lives in `programs/sbase-port/`; `rom.cmake` builds one ELF per name in `sbase_tools` from the tool's `.c` plus a shared `libsbase.a`, with only `main` exported (so unused library code is dropped). Why: tools share `libutil`/`libutf`, so a folder per tool under `programs/` would duplicate them; keeping upstream unchanged makes updates a re-copy. Newlib functions that allocate inside are rewritten in the port on the program's `malloc`, not in the kernel, so they add no ABI.
- **2026-12-05, `ls` colors by patching sbase.** `ls.c` colors directories and links when stdout is a terminal and `NO_COLOR` is unset (no flag). Why: keep the real tool; executables (any execute bit, 16.7c) are green too. Patches are marked `ACE PATCH`.
- **2026-12-05, `basename`/`dirname` in the sbase port.** POSIX versions in `programs/sbase-port/ace_compat.c`, not kernel exports. Why: pure functions, newlib has none; no ABI added.
- **2026-12-05, Regular expressions: musl's, in the sbase port.** musl 1.2.5's `regcomp`/`regexec`/`regerror`/`regfree` (TRE, MIT) copied unchanged into `programs/sbase-port/musl/` and linked into `grep` and `sed`; its `regex.h` replaces newlib's for sbase. Why: newlib's allocates from its own heap (internal RAM, untracked, leaks when a tool is killed); this one uses the tool's tracked PSRAM `malloc` and adds no kernel ABI. Alternative was a kernel wrapper tracking newlib's compiled regexes.
- **2026-12-05, sbase ports use `posix_spawnp` for `fork`+`exec`.** `env CMD` spawns, waits and ends with the child's status (126/127 when the spawn fails); `xargs` and `find -exec` spawn in place of `fork`; a failed spawn counts as the child's failed exit. `env -i` empties the environment through `unsetenv` (writing `*environ = NULL` would leak the kernel's strings). Marked `ACE PATCH`.
- **2026-12-13, gzip, gunzip and tar (3.15).** Deflate comes from zlib (latest release, zlib license), vendored unchanged in `sdk/zlib/` and compiled into each program that lists `ACE_ZLIB`, like libvterm (vterm.md, "libvterm (15.1)"): not a kernel ABI, and other programs can use it (pixed's `.fvb.gz`, 9.10c). `gzip`/`gunzip` are our own small front-end on zlib's `gz*` API (GNU gzip is GPL and large), one source built twice (`gunzip` with `-DGZ_DECOMPRESS`; no links on the ROM disk). `tar` is sbase's, and `-z` keeps sbase's design: tar spawns `/sys/sh/gzip` on a pipe (`comp`/`decomp` patched to `posix_spawnp`, `ACE PATCH`), so tar does not link zlib; the patch also waits for gzip and fails when gzip fails (upstream doesn't wait). Rejected: the chip ROM's miniz exported by the kernel (new ABI, old code, gzip framing ours to write), miniz vendored (a zlib subset); zlib linked into tar (a bigger patch to upstream). Andre's choices; plans `gzip.md` (3.15a), `tar.md` (3.15b).
- **2026-12-05, `strptime` in the sbase port.** Fixed-width numeric fields (`%Y %y %m %d %H %M %S`) in `ace_compat.c`; newlib's reads numbers greedily, so `touch -t 202001021530` failed. Not exported by the kernel.
- **2026-12-20, ps and kill (18.6.1).** `ps` is a new program (`programs/sh/ps/`, sbase has none) over
  `ace_proc_list`: columns PID, PPID, STATE, THR, MEM, NAME. `kill` is sbase's, ported like the
  others (`kill [-s SIG | -SIG] PID...`, `kill -l`). `uname` (18.3.1) is ported too.
