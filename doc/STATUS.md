# Status

## Done
- CLAUDE.md created.
- Design doc split into per-module files (`doc/modules/`), with `doc/design.md` as overview + index.
- Toolchain: ESP-IDF v6.1.1 project in `src/`, building for the ESP32-S3 N16R8 (16 MB flash, octal PSRAM). The needed ESP-IDF components are linked. `main.c` prints "Hello World!". Builds cleanly; not yet flashed to the board.
- Serial ports split: ESP-IDF console on native USB ("USB" port, `make log`/`make monitor`), UART0 ("UART" port, `make serial`) left free for kshell.

## Next
- Flash and check on the board (`make run` in `src/`), with both USB cables connected.
- Partition table: the default gives the app only 1 MB of the 16 MB flash. Pick a custom layout before the firmware grows.
- Decide directory names for the kernel modules (open question in design.md).
- Start on kshell over UART0 (the first thing to build): needs the UART driver set up by the firmware, since UART0 is no longer the console.
