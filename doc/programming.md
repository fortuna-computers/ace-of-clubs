# Writing programs for Ace of Clubs

> **Snapshot.** This document describes the system as of commit `36a5f4c`
> (2026-12-05, version 0.1). It is updated only on request, so newer
> features may be missing. The source of truth for the exported symbols is
> `kernel/loader/symbols.txt`.

This is the system as a program sees it: what a program is, how it runs, what
it can call, and where Ace of Clubs differs from a Unix system. For how the
kernel itself is built, see [kernel.md](kernel.md).

## What a program is

A program is a standard C program (`int main(int argc, char **argv)`),
compiled to an ELF file for the ESP32-S3's Xtensa CPU. It lives in a file:
the built-in ones are in the ROM disk (`/sys/hello`, `/sys/lua`), and others
can be copied to the SD card and run from there.

When you run a program, the kernel:

1. reads the ELF file and copies its code and data into **PSRAM** (each run
   gets its own copy);
2. **links** it: every function the program calls from outside itself
   (`printf`, `fopen`, `malloc_fast`...) is looked up by name in the kernel's
   symbol table. A program that uses a name the kernel does not export is
   refused (`ENOSYS`; the debug console names the missing symbol);
3. starts a **process** with its own task, stack, standard streams, file
   descriptors, current directory and memory, and calls `main`.

There is no MMU and no memory protection: programs are trusted. A program
that writes through a wild pointer can damage the kernel or other programs,
and a crash (for example a null-pointer read) restarts the whole computer.

## Building a program

For now programs are built with the firmware. Each folder `programs/<name>/`
is a program: the firmware build compiles all its `.c` files into
`/sys/<name>`.

```c
// programs/hello/hello.c
#include <stdio.h>

int main(int argc, char **argv)
{
    printf("Hello from %s!\n", argv[0]);
    return 0;
}
```

- Build with `make` in `kernel/` and flash. The program shows up as
  `/sys/hello`. To run it from the SD card, copy it there (kshell:
  `cp /sys/hello /sd/hello`).
- The C dialect is `gnu23`, compiled with `-Os -Wall -Wextra -Werror`.
  Warnings fail the build.
- Headers are the toolchain's standard C headers (newlib, the same C library
  the kernel uses), plus `<ace.h>` for Ace of Clubs' own calls. No ESP-IDF or
  FreeRTOS headers: programs see only the system's API.
- The build checks every program against the symbol table and fails, naming
  the symbol, if a program calls something the kernel does not export.
- Global constructors and destructors (`__attribute__((constructor))`,
  `.init_array`) are not supported: such a program is refused (`ENOEXEC`).
- Programs are small: 1.5–2 KB for the simple ones, about 176 KB for Lua.
  The build also keeps an unstripped copy (`build/.../programs/<name>.debug`)
  with symbols, for reading crash backtraces.

### Stack size

Every program gets an **8 KB** stack. A program that needs more declares it
in `kernel/main/rom.cmake`:

```cmake
set(program_stack_size_lua 65536)
```

The size is stored in the ELF file (`-z stack-size=N`) and the kernel gives
the program that much. Up to 16 KB the stack is in internal RAM; larger
stacks are in PSRAM (no measurable slowdown). The limit is 1 MB; a program
that asks for more is refused.

**A stack overflow is not caught per process**: it halts the computer. When a
process ends, the debug console logs how much stack it used
(`2 lua used 4396 of 65536 bytes of stack`); use that to pick a size with a
safe margin.

## Running and ending

- **Arguments.** `argv[0]` is the name the program was started with and
  `argv[argc]` is `NULL`, as in standard C.
- **Exit code.** Returning from `main` or calling `exit(code)` ends the
  process with that code. The shell that started it receives the code.
- **Stopped by others.** A process can also be stopped from outside. The
  exit code then follows the Unix shell convention, 128 plus the signal
  number:

  | Code | Meaning |
  | --- | --- |
  | 130 | Ctrl-C on the terminal |
  | 134 | `abort()`, or `free`/`realloc` of a pointer the program does not own |
  | 137 | `kill` from the shell |

  A stopped program gets no warning and can't catch or ignore the stop (no
  signals yet). It stops the next time it reads or writes the terminal; a
  program that does neither is stopped by force after 2 seconds.
- **Cleanup.** However a process ends, the kernel frees all the memory it
  allocated and closes all the files it left open. Buffered output in
  `FILE` streams is written before they are closed (except after a force
  stop, where buffered output to the terminal is dropped).
- **Limits.** At most 16 processes exist at once, counting ended ones whose
  parent has not collected their exit code yet.

## The terminal and standard streams

`stdin`, `stdout` and `stderr` are the process's own and are on the
terminal it was started from. They are file descriptors 0, 1 and 2, so
`write(1, ...)` and `printf` reach the same place.

- **Line input.** The terminal is in *canonical mode*: it edits the line
  itself (Backspace, Ctrl-U) and a read returns one whole line, `\n`
  included. Programs can't switch the terminal to raw mode yet, so a program
  can't read single key presses.
- **End of input.** Ctrl-D on an empty line is end of file: `fgets` returns
  `NULL` and `read` returns 0. Ctrl-D after some text sends that text
  without a `\n`. Each Ctrl-D is one end of file: reading again waits for
  more input (call `clearerr(stdin)` first when using stdio).
- **Ctrl-C** stops the foreground program (exit code 130).
- **Buffering.** `stdout` is line-buffered and `stderr` unbuffered. Reading
  `stdin` first flushes your `stdout`, so a prompt without a `\n` still shows
  before the program waits.
- **Output.** `\n` is sent to the terminal as `\r\n`. The terminal emulator
  at the other end handles ANSI escape sequences (colors, cursor moves).
- **Text** is UTF-8 in both directions; the line editor drops invalid bytes.
- `isatty(fd)` tells whether an fd is the terminal. `lseek` on the terminal
  fails with `ESPIPE`.
- A program started in the background (`&` in kshell) shares the terminal.
  If it reads input, it competes with the shell for the typed lines.

## Files

### Paths and mount points

Paths are Unix-style. Every top-level name is a mount point:

| Path | What | Notes |
| --- | --- | --- |
| `/` | the root | Read-only; lists the mount points. |
| `/sys` | the ROM disk | Read-only, flat (no subdirectories), built into the firmware. Files have no date. |
| `/sd` | first FAT partition of the SD card | Read-write. |
| `/sd2`, `/sd3`... | further FAT partitions | Read-write. |

- Each process has a **current directory**. It starts in the directory of
  the process that started it, and relative paths start from it
  (`fopen("notes.txt", "r")`). `chdir` and `getcwd` change and read it.
- A path, once resolved to an absolute one, can be up to 255 bytes long
  (`ENAMETOOLONG` beyond that). `.` and `..` work; `..` at `/` stays at `/`.
- File names are UTF-8. FAT is not case-sensitive: `a.txt` and `A.TXT` are
  the same file.
- File dates come from the system clock (see [Time](#time)).
- The SD card may be ejected while the computer runs (kshell `eject`), but
  not while files are open on it, unless forced.

### File descriptors and streams

Both levels work and can be mixed: `open`/`read`/`write`/`lseek`/`close` on
file descriptors, and `FILE` streams (`fopen`, `fdopen`, `fileno`).

- A process can hold **16 fds**, 0, 1 and 2 included. In practice the
  filesystem runs out first: **each SD partition allows only 4 open files**
  at once (for all processes together), and `/sys` allows 8. Past that,
  `open` fails with `ENFILE`.
- FAT file locks are on: opening a file that is already open for writing,
  or removing or renaming an open file, fails instead of corrupting the
  card.
- `fopen` modes are the standard ones. In append mode (`"a"`) every write
  goes to the end of the file, even after reading or seeking.
- `freopen(path, mode, stream)` works (`freopen("log.txt", "w", stdout)`
  redirects `stdout`, which stays fd 1). `freopen(NULL, mode, stream)`, which
  only changes the mode, is refused with `EINVAL`.
- `close(fd)` under an open stream leaves the stream working until
  `fclose`.
- **Not available yet:** reading directories (`opendir`, `readdir`),
  `stat`, `mkdir`, `dup`/`dup2`, and pipes. `remove` and `rename` work.

## Memory

| Call | Where | Use |
| --- | --- | --- |
| `malloc`, `calloc`, `realloc`, `strdup` | PSRAM (8 MB, shared by all programs) | Everything by default. |
| `malloc_fast` (`<ace.h>`) | internal RAM (fast, small, shared with the kernel) | Small, hot data where speed matters. |

- `free` works on both kinds; `realloc` keeps a block in the RAM it came
  from.
- `malloc_fast` refuses any allocation that would leave less than 64 KB of
  internal RAM free (the kernel's reserve) and returns `NULL`. Be ready to
  fall back to `malloc`.
- PSRAM is slower than internal RAM but sits behind a cache, so the
  difference mostly shows on large, scattered data.
- `free` or `realloc` of a pointer the program does not own (never
  allocated, already freed, or a pointer into the middle of a block) ends
  the program with exit code 134.
- Memory is freed when the program ends, so not freeing before exit is
  harmless (but a long-running program should still not leak).
- kshell's `ps` shows each process's PSRAM (its blocks plus its loaded code)
  and internal RAM use; `heap` shows the totals.

## Time

- `time()`, `localtime()`, `strftime()` and the rest of `<time.h>` work on
  the system clock, which the real-time clock chip sets at boot.
- Times are **local time**; there are no time zones (`TZ` is unset, so
  local time and UTC are the same).
- `sleep` and `usleep` let other processes run while waiting.

## Where Ace of Clubs differs from standard C

Most functions behave as in newlib (and so as the C standard says). These
are different:

| Function | Here |
| --- | --- |
| `exit`, return from `main` | End only this process (see [Running and ending](#running-and-ending)). |
| `abort` | Ends this process with exit code 134 (newlib's would halt the whole computer). |
| `malloc` family, `strdup` | Owned by the process and freed when it ends; a bad `free` ends it with 134. |
| `fopen`, `open`, `remove`, `rename`, `chdir`, `freopen` | Relative paths start at the process's current directory. |
| `freopen(NULL, ...)` | Refused (`EINVAL`). |
| `setlocale` | Only the `"C"` locale. |
| `signal` | Not supported: fails with `ENOSYS` and returns `SIG_ERR`. |
| `system` | Not supported: returns -1 (`ENOSYS`). `system(NULL)` returns 0 (no shell). |
| `tmpfile`, `tmpnam` | Not supported: return `NULL`. |
| `getenv` | Always `NULL`: there are no environment variables yet. |

## Ace of Clubs calls (`<ace.h>`)

```c
#include <ace.h>

// Like malloc, but in the chip's internal RAM: faster than PSRAM, but small
// and shared with the system. Returns NULL when it runs low (the system
// keeps a reserve). Release the block with free(); realloc() keeps it in
// internal RAM.
void *malloc_fast(size_t size);
```

## Standard C functions available

The full list of names a program may call. Anything not here makes the
program fail to build (and fail to load, if built elsewhere).

**stdio.h:** `printf` `fprintf` `sprintf` `snprintf` `vprintf` `vfprintf`
`vsnprintf` `puts` `fputs` `fputc` `putc` `putchar` `fgets` `fgetc` `getc`
`getchar` `fwrite` `fread` `fflush` `fopen` `fclose` `fdopen` `fileno`
`fseek` `ftell` `feof` `ferror` `clearerr` `remove` `rename` `perror`
`setvbuf` `ungetc` `freopen` `tmpfile` `tmpnam`, and the streams `stdin`
`stdout` `stderr`.

**stdlib.h:** `exit` `malloc` `calloc` `realloc` `free` `atoi` `atol`
`strtol` `strtoul` `strtod` `abs` `labs` `qsort` `bsearch` `rand` `srand`
`abort` `getenv` `system`.

**string.h:** `memcpy` `memmove` `memset` `memcmp` `memchr` `strlen`
`strcmp` `strncmp` `strcpy` `strncpy` `strcat` `strncat` `strchr` `strrchr`
`strstr` `strspn` `strcspn` `strdup` `strerror` `strpbrk` `strcoll`.

**ctype.h:** `isalnum` `isalpha` `isdigit` `isspace` `isupper` `islower`
`isxdigit` `isprint` `ispunct` `toupper` `tolower`.

**math.h:** `sin` `cos` `tan` `asin` `acos` `atan` `atan2` `sqrt` `pow`
`exp` `log` `log10` `floor` `ceil` `fabs` `fmod` `frexp` `ldexp`.

**fcntl.h, unistd.h:** `open` `close` `read` `write` `lseek` `isatty`
`chdir` `getcwd`.

**time.h, unistd.h:** `time` `clock_gettime` `localtime_r` `gmtime_r`
`mktime` `strftime` `sleep` `usleep` `clock` `difftime` `localtime`
`gmtime`.

**setjmp.h, signal.h, locale.h:** `setjmp` `longjmp` `signal` `setlocale`
`localeconv`.

**errno.h:** `errno`.

Arithmetic the CPU lacks (64-bit division, `double` operations) comes from
the compiler's own helper library, linked into each program, and needs
nothing from the kernel. Watch out for functions the compiler may call on
its own: for example, `printf("hi\n")` is often turned into `puts("hi")`.
Both are exported, so this is fine here, but a newly used function may need
adding to the symbol table.

## Not available yet

These are planned (see `.claude/TASKS.md`) but not there today: environment
variables, pipes and redirection, directory listing, `dup`, threads,
signals and catching Ctrl-C, raw terminal input, sockets and networking,
graphics, sound, and a way to build programs outside the firmware tree. The
set of exported calls will be reviewed and frozen as "OS API v1" (task 4.1);
until then, programs may need recompiling after a system update.
