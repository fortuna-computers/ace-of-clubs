# Build system

## The firmware

The firmware is an **ESP-IDF v6.1.1 project** for the ESP32-S3 N16R8 in `kernel/`,
driven by a Makefile wrapper. In each shell, once:

```sh
source load-esp32.sh     # in kernel/
```

| Command | What it does |
|---|---|
| `make` | build `build/esp32s3/ace-of-clubs.bin` (quiet; `V=1` for the full log) |
| `make flash` | flash over the "USB" port (native USB) |
| `make monitor` | the debug console on the "USB" port |
| `make serial` | the computer's terminal on the "UART" port |
| `make run` | flash, then monitor |
| `make menuconfig` | edit the ESP-IDF configuration |
| `make size` | memory usage |
| `make test` | host unit tests that changed, and the SDK checks |
| `make test-all` | every host unit test, whether or not it changed |
| `make art` | the UI art sheet into C files ([File formats](../developer/formats.md#ui-art-sheet)); needs Pillow |
| `make examples-test` | the inline examples of `doc/` |
| `make doc-check` | the links of `doc/`: files, anchors, README lists, unique names |
| `make board-test` | the board test battery over the UART |
| `make board-test-off` | turn test mode off and reboot (for a board a killed run left in it) |
| `make reset`, `make erase`, `make clean` | restart, erase the flash, clean |

The wrapper only forwards to `idf.py`; ESP-IDF's CMake and Ninja do the build.
The firmware is **a single ESP-IDF component**: `kernel/main/CMakeLists.txt` lists
every module folder. The module interfaces are headers directly in `kernel/` and
`kernel/drivers/` (included as `"fs.h"` and `"drivers/tty.h"`), and each module's
sources and private headers live in `kernel/<module>/` or `kernel/drivers/<driver>/`.

**The version.** `uname()` ([sys/utsname.h](../developer/posix/utsname.md)) reports the release
from `PROJECT_VER` in `kernel/CMakeLists.txt`: bump it there by hand. Its `version` field, the
git short hash and the build date, comes from `kernel/main/build_time.cmake`, which rewrites
the stamp file whenever a kernel source changes (`-dirty` marks a tree with uncommitted changes).

Settings are in `kernel/sdkconfig.defaults` (octal PSRAM, 240 MHz, the custom
partition table, FatFs with UTF-8 names and file locks, the elf_loader choices,
FreeRTOS run-time statistics, lwIP and mbedTLS), and the flash layout in
`kernel/partitions.csv` (see [Memory](memory.md)).

## The ROM disk and `/sys`

`kernel/main/rom.cmake` packs the `programs/` folder into `rom.bin`, the image of
the `rom` flash partition (`kernel/tools/mkrom.py`; format in
[File systems](filesystems.md)). `make flash` writes it with the firmware, and
ESP-IDF's fast reflash writes only the sectors that changed, so a change to a
program rewrites only `rom`. The kernel does not relink when only a program
changed:

- every plain file is a file of the image;
- every subfolder `programs/<name>/` is a program: its `.c` files are compiled into
  the ELF file `<name>`; a subfolder named `<name>.so` is a Lua C module;
- folders listed in `rom_subdirs` (such as `tests`) are directories of the disk;
- every `doc/**/*.md` page is a file of `/sys/doc/` at the same relative path
  (the `.png` pictures too, not the `.fvb`);
- the sbase tools are built one ELF each from `programs/sbase/` and the port code in
  `programs/sbase-port/`, from the names in `sbase_tools`;
- the Teal compiler (`programs/teal/`) is installed as `/sys/sh/tl` and `/sys/lualib/tl.lua`;
  `tl.lua` and `argparse.lua` are precompiled with a Lua 5.5 `luac` from the PC (found
  in `PATH` or `~/.local/lua55/bin`, built from lua.org's source with `make linux`
  and `make install INSTALL_TOP=~/.local/lua55`), or installed as source, which loads
  about ten times slower, when there is none;
- `tl.lua` is patched first by `programs/teal-port/tl_lua.sed`, so that it loads the
  type-checked standard library from `/sys/lualib/tl_stdlib.luac`; that file is built by
  `programs/teal-port/tl_snapshot.lua`, run with the PC's Lua 5.5 (`lua` and `luac`
  from the same places); without one there is no such file (with a CMake warning), and
  `tl` checks the standard library itself in every run;
- per-program stack sizes and compiler flags are set in the same file, and the shared
  libraries a program uses (`program_uses_<name>`, short names as `USES`);
- shared libraries are built by `ace_library` (`rom_library` in `rom.cmake`) into
  `/sys/lib/lib<name>.so.<n>` ([shared libraries](../developer/shared-libraries.md));

Programs are compiled with the SDK's own recipe and the same cross-compiler, with
the standard C headers and the SDK's, and nothing from ESP-IDF. The SDK's check
fails the build when a program uses a symbol that `sdk/symbols.txt` does not list
and no library it links defines as a function, or a variable of a library.

## The SDK

`sdk/` holds what is needed to build a program outside the tree: `ace.mk` (make)
and `ace-program.cmake` (CMake) are the same recipe and must change together;
`make test` builds `sdk/example` (a program, a Lua module, a shared library and a
program that uses it) with each and fails if the two differ byte for byte; it also
checks that a program using a library's variable is refused (`test/sdk-libvar/`). See [Getting started with the SDK](../developer/getting-started-sdk.md).

## Tests

- **`make test`** runs the host unit tests: plain-C parts of the modules (the
  line editor, paths, memory lists, pipes, the Wi-Fi retry policy, the widget
  library's logic and so on) built with the PC's compiler, with no board and no
  ESP-IDF. With the ESP-IDF environment loaded it also checks the SDK's two recipes
  and runs the self-tests of the examples checker and the link checker.
  It is incremental and parallel: each test leaves a stamp `build/host/<test>.ok`
  and reruns only when its sources, a header they include or a file it reads
  changed (so a run after a small change takes seconds). `make test-all` reruns
  everything; `J=<n>` sets the number of parallel jobs (default: every core). A
  test's output is in `build/host/<test>.log`; a failure prints `FAIL <test>` and
  that log. Each test runs under a cap of 384 MB of address space and 120 s
  (`TEST_VMEM_KB=<kb>` and `TEST_TIMEOUT=<s>` override them), so a runaway test
  fails with ENOMEM or a timeout instead of freezing the machine (on the Pi, running
  out of memory trips the hardware watchdog and reboots it); the largest test needs
  under 128 MB. The rules are in `test/host.mk`: to add a host test, add one block there
  (its sources, flags and libraries) and its name in `TESTS`.
- **`make examples-test`** builds and parses the inline examples of `doc/`.
- **`make doc-check`** (`kernel/tools/doc-links.py`, standard library only) lists the
  links of `doc/` that point to a missing file or heading, the pages that no README
  lists and the duplicate file names, as `file:line: message`; it exits 1 if it finds
  any. `make test` runs its self-test.
- **`make board-test`** (`test/board/`, about 36 minutes) drives `sh` over the UART
  from a PC through the CH340 and checks what the board does; see
  `test/board/README.md`.

## Documentation

`doc/` is the single source of truth for the documentation; there is no site
generator. It is browsed on GitHub, and `rom.cmake` copies it into the firmware's ROM disk
(`/sys/doc`) for the Help application.
