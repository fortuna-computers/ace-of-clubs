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

## Graphics

Programs draw on the graphics card by sending it the card's own command
bytes, built with its client library, `<fortuna_client.h>` (in
`fortuna_client/`, a copy of the card's `client/`; `fortuna_client/update.sh`
refreshes it). The kernel only moves bytes: there are no drawing calls in the
ABI.

- Build: add the library to the program's sources, `$(ACE_FORTUNA_CLIENT)` in
  the make rule's prerequisites, or `SOURCES hello.c ${ACE_FORTUNA_CLIENT}`
  with CMake. Unused functions are dropped at link time.
- Open: `int fd = ace_gpu_open(ACE_GPU_EVENTS)` (`<ace/gpu.h>`). Only one fd
  at a time reads events (a second `ACE_GPU_EVENTS` open: `EBUSY`); any
  number may write (`ace_gpu_open(0)`). `ENODEV`: no card answered.
- Draw: fill a buffer with builders (`fc_mode_switch`, `fc_clear`, `fc_line`,
  `fc_text`...; each returns the bytes it wrote, or -1 when the buffer is
  full) and `write()` it. Each `write()` reaches the card whole, never mixed
  with another process's; it returns the full size, or -1 with `EIO` if the
  card stopped taking bytes (the buffer is lost).
- Events: `read()` on the events fd gives whole events, raw (as many as fit;
  `EINVAL` if the buffer can't hold the next one, 22 bytes at most:
  `FC_EVENT_MAX_SIZE`); feed each byte to `fc_parser_feed()`. It waits for one
  unless `O_NONBLOCK` (`fcntl`; then `EAGAIN`); `poll()` says `POLLIN` when one
  is waiting. Events that come while no events fd is open are dropped, and so
  are the oldest when 4 KB of them wait unread.
- Frames: in double-buffer mode, `fc_swap` shows the frame at the next VSync,
  and the card runs nothing after it until then. To know when a frame
  flipped, send `fc_swap` then `fc_echo(n)`: the `FC_EV_ECHO` n comes just
  after the flip. That paces a drawing loop at the monitor's rate.
- When the last gpu fd closes (also on exit, a crash or a kill), the card
  goes back to terminal mode and sh's screen returns.
- kshell takes the screen in terminal mode. When it leaves, the events fd
  gets an `FC_EV_INFO` the program didn't ask for, with `mode` terminal:
  switch the mode back and redraw everything. Handle info events at any time.
- `ace_gpu_terminal_mode()` gives `EBUSY` while a gpu fd is open.

Samples: `programs/tests/gfxdemo/` (drawing, events, frame pacing) and
`programs/tests/gputest/`.

## GUI programs

Programs with windows don't open the card: they are clients of the window
manager (`/sys/wm`, started with `wm &`), which owns the card in GUI mode,
draws frames and gives each program its own windows' events. The client
library is `<wm_client.h>` (in `wm/`): `wm_connect`, `wm_window_create`,
`wm_draw` (the same `fc_*` command bytes, for one window's client part),
`wm_event_next`. Build with `$(ACE_WM_CLIENT)` in the make rule's
prerequisites, or `SOURCES app.c ${ACE_WM_CLIENT}` with CMake (it brings the
card's library too). The full interface, protocol and rules will be in
`doc/` (12.2); samples: `programs/tests/wmdemo/` and `programs/tests/wmtest/`.

Programs with widgets use the widget library `<ui.h>` (in `ui/`) on top of
it: windows made of widgets, `ui_run`, callbacks. Build with `$(ACE_UI)`
(make) or `${ACE_UI}` (CMake), which brings the WM's and the card's
libraries too. `ui/ui.h` is the reference; sample: `programs/tests/uidemo/`.

## Terminal emulation

libvterm (Paul Evans, MIT; `vterm/`, upstream files unchanged, version in
`vterm/README.ace`) parses VT220/xterm escape sequences and keeps the screen:
`vterm_new()`, `vterm_input_write()`, `vterm_screen_get_cell()`... Build with
`$(ACE_VTERM)` (make) or `${ACE_VTERM}` (CMake); upstream's code warns under
`-Wall -Wextra`, so build such a program with `-w` (make: `CFLAGS += -w`;
CMake: `CFLAGS -w`). It allocates with the program's `malloc` (PSRAM), about
75 bytes a cell (both screens): a 25x80 terminal costs ~147 KB, 50x160
~583 KB. Reference: `vterm/include/vterm.h` and upstream's documentation;
sample: `programs/tests/vtdump/`.

## Terminal widget

`ui/ui_term.h` is a terminal in a widget: `ui_term_new()` makes a rows x cols
grid, `ui_term_write()` feeds it what a terminal receives (text and escape
sequences, parsed by libvterm), and the `UI_TERM_INPUT` event carries what it
sends back (keys, replies). Also `UI_TERM_RESIZED`, `UI_TERM_TITLE` and
`UI_TERM_BELL`. It takes every key and draws with the graphics card's palette
(16 ANSI colors, bold as bright). Build with `$(ACE_UI_TERM)` (make) or
`${ACE_UI_TERM}` (CMake), which bring libvterm and the widget library; build
such a program with `-w` for libvterm's sake. `ui_term.h` is the reference;
sample: `programs/term/` (the `term` program, which glues it to a pty).

## What a program is

- Standard C (C23 by default), newlib's headers plus `include/`: `<ace.h>`
  (core: `ACE_API_VERSION`, `ace_malloc_fast`), one `<ace/AREA.h>` per kernel
  area (`proc`, `tty`, `fs`, `sd`, `gpu`, `utf8`, `path`, `tls`), and the system's own
  `<termios.h>`, `<sys/ioctl.h>` and `<pty.h>` (`openpty`).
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
| `fortuna_client/` | The graphics card's client library (vendored; `SOURCE` says from which commit, `update.sh` refreshes it). |
| `example/` | A sample program and Lua module with both build files. |
