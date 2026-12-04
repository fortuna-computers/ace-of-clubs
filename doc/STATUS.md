# Status

## Done
- CLAUDE.md created.
- Design doc split into per-module files (`doc/modules/`), with `doc/design.md` as overview + index.
- Toolchain: ESP-IDF v6.1.1 project in `src/`, building for the ESP32-S3 N16R8 (16 MB flash, octal PSRAM). The needed ESP-IDF components are linked. `main.c` prints "Hello World!". Builds cleanly; not yet flashed to the board.
- Serial ports split, checked on the board: `printf` and ESP-IDF logs on native USB ("USB" port, `make monitor`); the terminal on UART0 ("UART" port, `make serial`), written directly with the UART driver. `main.c` clears the screen (ANSI) and prints "Hello World!" there.
- TTY driver (`src/kernel/drivers/tty/`, first kernel module, its own ESP-IDF component): UART0 backend, canonical mode with echo/Backspace/Ctrl-U, raw mode. `main.c` echoes typed lines. Host tests pass (`make test`); checked on the board through the USB-serial bridge.
- User manual started in `manual/`.
- TTY mirror: all terminal traffic is logged on the debug console (`make monitor`), checked on the board.
- kshell (`src/kernel/kshell/`): boots to "Welcome to kshell!" with `ram`, `wram`, `mmap` and `help`. `ram` reads DRAM, IRAM, ROM, RTC RAM and MMU-mapped flash/PSRAM. Host tests pass; checked on the board.
- kshell command history: Up/Down recall earlier commands (`kshell_line.c`, own line editor in raw TTY mode). Host tests pass; checked on the board.

## Next
- Partition table: the default gives the app only 1 MB of the 16 MB flash. Pick a custom layout before the firmware grows.
- Bench wiring: the Pi's UART wires were removed; UART0 goes to the video card and, through the bridge, to the Pi over USB. `make uart` removed. Typing from the card and the bridge at once won't work (both drive GPIO44).
- Possible: Espressif QEMU to run the firmware without the board (needs OK for a new tool).
- kshell: more inspection commands (heap, tasks); Ctrl-C to stop long output.
- Review `doc/OPEN_QUESTIONS.md` (TTY input choices, kshell choices).
