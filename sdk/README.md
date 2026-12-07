# Ace of Clubs program SDK

Everything needed to build a program for Ace of Clubs outside the firmware
tree. The firmware builds its own programs (`/sys`) with the same files.

## What you need

The ESP-IDF cross-compiler, `xtensa-esp32s3-elf-gcc`, on `PATH` (ESP-IDF's
`export.sh`; in this repo, `source kernel/load-esp32.sh`), and `cmake` (also used by
the make recipe, for the symbol check).

## Building

With make (`example/Makefile`):

```make
include path/to/sdk/ace.mk

build/hello: hello.c $(ACE_DEPS)
	$(ACE_LINK)
```

`make` gives `build/hello`. Per program, as target-specific variables:
`ACE_STACK_SIZE` (bytes), `CFLAGS`, `LDFLAGS`, `LDLIBS`. `ACE_BUILD` (default
`build`) holds the SDK's libgcc copy.

With CMake (`example/CMakeLists.txt`):

```cmake
cmake_minimum_required(VERSION 3.16)
project(hello NONE)
include(path/to/sdk/ace-program.cmake)
ace_program(hello SOURCES hello.c)
```

`cmake -B build && cmake --build build` gives `build/hello` (target `ace_hello`).
Options: `STACK_SIZE`, `CFLAGS`, `LDFLAGS`, `LIBS`, `DEPENDS`, `OUTPUT_DIR`,
`NO_TARGET` (see the top of `ace-program.cmake`).

Both give the same file, byte for byte (`make test` in `kernel/` checks it).
Copy it to the SD card and run it by path from `sh` (`/sd/hello`).

## Lua C modules

A module is built the same way, with `$(ACE_LINK_LUA_MODULE)` (make; the
target names the file, `build/hellomod.so`) or
`ace_lua_module(hellomod SOURCES hellomod.c)` (CMake; target
`ace_hellomod.so`), same options but no stack size. It gets Lua 5.5's headers
(`lua/`), exports only its `luaopen_*` functions, and may call Lua's C API
besides the kernel's names. Copy it to `/sd/lib/lua/` on the card; in `lua`,
`require "hellomod"`. On the board the kernel's `dlopen` gives each `lua`
process its own copy, linked to that process's Lua. Sample:
`example/hellomod.c`.

## What a program is

- Standard C (C23 by default), newlib's headers plus `include/`: `<ace.h>`
  (core: `ACE_API_VERSION`, `ace_malloc_fast`), one `<ace/AREA.h>` per kernel
  area (`proc`, `tty`, `fs`, `sd`, `gpu`, `utf8`, `path`, `tls`), and the system's own
  `<termios.h>` and `<sys/ioctl.h>`.
- An ELF shared object whose entry point is `main(argc, argv)`, linked with no
  C library: every name it leaves undefined is looked up by the loader on the
  board, in `symbols.txt` (the ABI). The build fails, naming the symbol, if one
  is not there.
- The stack is 8 KB unless the program asks for more (written into the ELF
  file's `PT_GNU_STACK` header): up to 16 KB in internal RAM, more in PSRAM, at
  most 1 MB.
- `rodata_align.c` is linked into every program to work around an elf_loader
  bug (see the file).

## Files

| File | |
|------|-|
| `include/` | Headers for programs. |
| `symbols.txt` | The symbols programs may use (the ABI). The kernel's loader table is generated from it. |
| `ace.mk`, `ace-program.cmake` | The build recipe, for make and for CMake. Change both together. |
| `symbols.cmake`, `check_program.cmake` | Reading `symbols.txt`; the check run after each link. |
| `rodata_align.c` | Linked into every program. |
| `include/dlfcn.h` | `dlopen` and friends (modules), with this system's limits. |
| `lua/` | Lua's headers for C modules (copies of `programs/lua/`'s; `make test` checks) and `lua-module.map`. |
| `example/` | A sample program and Lua module with both build files. |
