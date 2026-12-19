# Shared libraries

A shared library is code that many programs use, kept in **one file** in
`/sys/lib` instead of a copy inside each program. A program that uses one names
it in its ELF file; when the program starts, the loader loads the library into
the program's process, before the program itself.

Shared libraries save **flash**, not memory: each process that uses a library
gets its own copy in PSRAM, with its own globals (see
[Processes and the program loader](../internals/processes.md#shared-libraries)
for why). A whole library costs a process a little more PSRAM than the part of
it a program would have linked statically.

## Using a library

Name the libraries a program uses by their short name (`ui`, not `libui.so.1`).
The SDK builds each one in your build folder the first time a program asks for
it, from the same sources as `/sys/lib`'s copy, and links the libraries it
needs too.

CMake:

```cmake
ace_program(hello SOURCES hello.c USES ui)
```

make (`ACE_USES` as a target-specific variable, or set once for the whole
Makefile):

```make
$(ACE_BUILD)/hello: ACE_USES = ui
$(ACE_BUILD)/hello: hello.c $(ACE_DEPS)
	$(ACE_LINK)
```

Lua C modules take `USES` (`ACE_USES`) the same way. The SDK's libraries
(`ACE_SDK_LIBRARIES` in `sdk/ace-program.cmake` and `sdk/ace.mk`):

| Name | File | Needs | What |
|---|---|---|---|
| `wm` | `libwm.so.1` | | [window manager client](gui/wm-client.md), card client |
| `ui` | `libui.so.1` | `wm` | the [widget library](gui/ui.md) |
| `z` | `libz.so.1` | | [zlib](zlib.md) |
| `image` | `libimage.so.1` | `z` | the [image library](image.md) |
| `uiview` | `libuiview.so.1` | `ui`, `image` | [document view](gui/ui-view.md), md4c |
| `uicode` | `libuicode.so.1` | `ui` | [code editor](gui/ui-code.md), regex |
| `uiterm` | `libuiterm.so.1` | `ui` | [terminal widget](gui/ui-term.md), libvterm |
| `audio` | `libaudio.so.1` | | the [audio file reader](audiofile.md) with WAV, MP3, MOD and XM |
| `game` | `libgame.so.1` | `audio`, `wm` | the [game library](../game/README.md) |

Name only what the program calls: `USES uiview` brings `ui`, `wm`, `image` and
`z` too. The bookmarks dialog and the network libraries
(HTTP, FTP, Gopher, mail) are static: add their sources (`_ONLY` forms leave out
what a used library already has: `ACE_UI_BM_ONLY`,
`ACE_HTTP_ONLY`, `ACE_LIBGIT2_ONLY`).

**Static instead:** a program can still link its own copy, as before, by
adding the library's sources (`SOURCES ${ACE_UI}`, or `$(ACE_UI)` in the
prerequisites). It then does not depend on `/sys/lib`.

## Writing a library

CMake:

```cmake
ace_library(hello VERSION 1 SOURCES hellolib.c)
ace_program(hellouse SOURCES hellouse.c USES hello)
```

`ace_library(<name> VERSION <n> SOURCES ... [NEEDS <library>...])` builds
`lib<name>.so.<n>`. `NEEDS` names the libraries it uses, like a program's
`USES`. Every global function of the library is exported.

make: a rule whose target is the versioned file, with `$(ACE_LINK_LIBRARY)`;
a program that uses it lists the file among its prerequisites:

```make
$(ACE_BUILD)/libhello.so.1: hellolib.c $(ACE_DEPS)
	$(ACE_LINK_LIBRARY)

$(ACE_BUILD)/hellouse: hellouse.c $(ACE_BUILD)/libhello.so.1 $(ACE_DEPS)
	$(ACE_LINK)
```

`sdk/example/` builds this pair both ways.

The board looks up a library named without a path in `/sys/lib`, which is
the ROM: a library of your own is for now built and checked, but not yet
installable on the SD card.

## Versions

A library's file name carries a version: `libui.so.1`. It goes up when a
function's arguments or a public struct change. A program built against
`libui.so.1` names that file, so on a system that has only `libui.so.2` it
fails to start (the library is "not found") instead of calling functions
whose arguments changed. Old versions are not kept in `/sys/lib`: rebuild the
program.

## Functions only

Programs and libraries share **functions**, not variables: the loader binds
only exported functions. A program that uses a library's variable fails the
build:

```sh
hellouse uses counter, a variable of libhello.so.1: libraries share functions only
```

Give the library a function that returns (or sets) the value instead.

## Errors at run time

- A library missing from `/sys/lib`: the program does not start. sh prints
  `no such file` with the program's name and `$?` is 127; the debug console
  names the library (`<program>: needs <library>: not found`).
- A module (`dlopen`) that needs a missing library: `dlopen` fails and
  `dlerror` says `libx.so.1: not found (needed by /path/module.so)`
  ([dlfcn.h](posix/dlfcn.md)).
- A function the library no longer has: the program does not start
  (`ENOSYS`, as for a function the kernel does not export); the debug console
  names it.
- At most 8 libraries named by one file and 16 in one process.
