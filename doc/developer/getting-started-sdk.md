# Getting started with the SDK

Everything needed to build a program for Ace of Clubs outside the firmware
tree is in the `sdk/` folder of the repository: the headers, the list of
system calls, and the build recipes for make and CMake. The firmware builds its
own programs (`/sys`) with the same files.

## What a program is

- A standard C program (C23 by default) with `int main(int argc, char **argv)`,
  using newlib's headers plus the ones in `sdk/include/`: `<ace.h>`, one
  `<ace/AREA.h>` per kernel area ([Ace of Clubs headers](ace/README.md)), and
  the system's own `<termios.h>`, `<sys/ioctl.h>` and `<pty.h>`.
- An ELF shared object for the Xtensa CPU whose entry point is `main`, linked
  **with no C library**. Every name the program leaves undefined is looked up by
  the loader on the board in the system's list of calls (`sdk/symbols.txt`).
  The build fails, naming the symbol, if one is not there.
- Loaded into PSRAM when it runs, as its own **process**: its own memory (freed
  when it ends), open files, environment and current directory. A fault (a bad
  pointer, say) ends only that process.
- There is no memory protection: a stray write into the kernel or another program goes unnoticed.
- No `fork`, no `exec`, no signal handlers, no global constructors. See
  [POSIX and standard C headers](posix/README.md) for what exists.

## What you need

The ESP-IDF cross compiler, `xtensa-esp32s3-elf-gcc`, on `PATH`, and `cmake`
(also used by the make recipe, for the symbol check). In this repository:

```sh
source kernel/load-esp32.sh
```

## A first program

```c
#include <stdio.h>

int main(int argc, char **argv)
{
    printf("Hello from %s!\n", argv[0]);
    return 0;
}
```

### Building with make

`sdk/example/Makefile` is a sample. Include `ace.mk` and write one rule:

```make
include path/to/sdk/ace.mk

build/hello: hello.c $(ACE_DEPS)
	$(ACE_LINK)
```

`make` gives `build/hello`. Per program, as target-specific variables:
`ACE_STACK_SIZE` (bytes), `CFLAGS`, `LDFLAGS`, `LDLIBS` and `ACE_USES` (the
[shared libraries](shared-libraries.md) it uses). `ACE_BUILD` (default
`build`) holds the SDK's copy of libgcc.

### Building with CMake

```cmake
cmake_minimum_required(VERSION 3.16)
project(hello NONE)
include(path/to/sdk/ace-program.cmake)
ace_program(hello SOURCES hello.c)
```

`cmake -B build && cmake --build build` gives `build/hello` (target
`ace_hello`). Options: `STACK_SIZE`, `CFLAGS`, `LDFLAGS`, `LIBS`, `DEPENDS`,
`USES` ([shared libraries](shared-libraries.md)), `OUTPUT_DIR` and `NO_TARGET`;
the top of `ace-program.cmake` explains each.

Both recipes give the same file, byte for byte.

## Running it

Copy the file to the SD card and run it by path from `sh`:

```sh
/sd/hello
```

To run it from the ROM disk it has to be part of the firmware: a folder in
`programs/` (see [Build system](../internals/build.md#the-rom-disk-and-sys)).

## The stack

A program gets an **8 KB** stack unless it asks for more. Set `ACE_STACK_SIZE`
(make) or `STACK_SIZE` (CMake); the size is written into the ELF file. Up to
16 KB the stack is in internal RAM while there is room (else in PSRAM), larger
ones in PSRAM; the most is 1 MB ([memory](../internals/memory.md#stacks)).

`posix_spawn` and `system` load the new program and its shared libraries on
the caller's stack, so a program that starts others, above all from a UI
callback, needs about 16 KB (the file manager, the IDE and Settings have 16 KB).

A stack overflow is not caught per process and halts the computer. When a
process ends, the debug console logs how much stack it used (`used 4396 of
65536 bytes of stack`): use it to choose a size with a margin.

## Running and ending

- `argv[0]` is the name the program was started with, and `argv[argc]` is
  `NULL`.
- Returning from `main` or calling `exit(code)` ends the process with that code;
  the shell that started it gets the code.
- A process stopped from outside, or one that faults, ends with a code that
  follows the Unix convention (128 plus a number):

| Code | Meaning |
|---|---|
| 130 | Ctrl-C on the terminal |
| 134 | `abort()`, or `free` of a pointer the program does not own |
| 137 | killed (`kill`, or a force-stop) |
| 139 | a bad address (null pointer, wild pointer) |
| 132 | an illegal instruction |
| 135 | a bus error (unaligned access) |
| 136 | a division by zero |
| 141 | writing to a pipe no one reads |

When a process ends, its memory is freed, its files are closed and its
children are orphaned.

## Memory

`malloc` allocates in PSRAM (8 MB, slower) and every block belongs to the
process. `ace_malloc_fast()` (in `<ace.h>`) allocates in the chip's internal
RAM, which is faster but small and shared with the system, and returns `NULL`
when the system's reserve would be touched. Release both with `free()`.

## Time

The clock holds UTC; the time zone is the fixed offset `clock.utc_offset`, so
`localtime()` gives local time and `gmtime()` UTC ([time.h](posix/time.md)). See
[the time example](examples/ex-time.md).

## Lua C modules

A module is built the same way, with `$(ACE_LINK_LUA_MODULE)` (make; the
target names the file, `build/hellomod.so`) or `ace_lua_module(hellomod SOURCES
hellomod.c)` (CMake; target `ace_hellomod.so`), with the same options but no
stack size. It gets Lua 5.5's headers (`sdk/lua/`), exports only its
`luaopen_*` functions, and may call Lua's C API besides the system's calls.
Copy it to `/sd/lib/lua/` on the card, then `require "hellomod"` in `lua`. The
kernel's `dlopen` gives each `lua` process its own copy, linked to that
process's Lua. A sample is `sdk/example/hellomod.c`. See also
[Lua modules](lua/README.md).

## Other libraries

- Programs that draw on the graphics card use `<fortuna_client.h>`: see
  [ace/gpu.h](ace/ace-gpu.md).
- Compression (gzip, deflate): see [zlib](zlib.md).
- Programs with windows and widgets, and libvterm (a terminal emulator
  library): see [GUI development](gui/README.md).
- Regular expressions, a Markdown parser, libvterm and cryptography: see
  [Other libraries](libs.md).
