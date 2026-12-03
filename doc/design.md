# Fortuna 7

Fortuna 7 is a homebrew computer: an ESP32-S3 board running a custom OS on FreeRTOS, with a separate Pico 2 video card (the Fortuna Graphics Card). Programs are written in standard C, compiled to native ELF files and loaded from the SD card.

## Hardware

| Component | Role | Connection |
| --- | --- | --- |
| ESP32-S3-DevKit N16R8 | Main CPU: 16 MB flash, 8 MB PSRAM, Wi-Fi | — |
| Fortuna Graphics Card | Video (VGA), keyboard and mouse | SPI |
| SD card | Storage (FAT) | SPI (for now) |
| External DAC | Audio to a 3.5 mm headphone jack | I2S |
| Real-time clock | Keeps time while off (coin cell) | Not decided; usually I2C |
| External I/O port | Connecting other devices | Not decided; I2C and/or SPI |

The Fortuna Graphics Card is a separate project (Raspberry Pi Pico 2). It has three video modes (serial terminal, user interface, games), handles the keyboard and mouse, and does much of the drawing. Its SPI protocol is documented in that project.

## Architecture

The OS runs on FreeRTOS and has two levels:

- **Kernel**: processes, memory, file system, system calls, IPC, networking, drivers, terminal and the kernel shell (kshell). Each component lives in its own source directory.
- **Built-in applications**, stored in flash with the firmware: the shell, the GUI, the C compiler and an interpreted language.

Boot: during early development the computer boots to kshell on the serial terminal (UART). The final goal is to boot straight into the GUI, which the kernel starts as an application.

## Kernel

### Processes and threads

- FreeRTOS only has tasks, so the OS adds processes: a process table where each process owns its resources (files, memory, windows, sockets) and one or more threads.
- Each thread is a FreeRTOS task. Ending a thread stops only that task.
- Programs are ELF files loaded by Espressif's elf\_loader. They are standard C: main() gets argc/argv and returns an exit code.
- When a process ends, the OS stops its threads and frees everything it held, as Linux does.

### Memory

- Internal RAM (\~512 KB, fast) holds the OS, drivers and task stacks. The 8 MB PSRAM holds programs and their data.
- malloc and free go through the OS API, so each allocation belongs to a process.
- Programs also get a fast allocator for internal RAM. It returns an error when that RAM runs out; the program decides whether to fall back to malloc.
- Protection: the S3 cannot isolate processes. The OS trusts programs, but catches CPU faults in a program and kills only that process instead of rebooting. Stack guards and heap checks may be added later.

### File system

- DOS-style drive letters with forward slashes: A: is the SD card's first partition (then B:, C:), and Z: holds the built-in applications in flash. Example: A:/games/tetris. The OS translates drives to ESP-IDF's VFS mount points internally. Each process has its own current drive and directory, inherited from the process that started it.
- The SD card uses FAT through FatFs, which ESP-IDF includes and mounts into its VFS layer.
- Programs use the standard C file functions (fopen, fwrite…), exported by the OS so file access goes through the Fortuna 7 API.

### System calls (API)

Each program records only the names of the OS functions it uses; elf\_loader resolves them at load time from the OS symbol table. Programs need recompiling only when the ABI changes. ABI rules:

- Never change an exported function's signature; add a new function (CreateWindow → CreateWindowEx).
- Only add symbols; never remove them.
- Hide OS structs behind opaque handles (like HWND).
- Expose an API version that programs can check and the loader can enforce.

### IPC

A kernel module for processes to talk to each other. Leaning toward message queues, built on FreeRTOS queues.

### Networking

A kernel module for Wi-Fi networking, built on ESP-IDF's lwIP stack and its BSD sockets API.

### Terminal, input and kshell

- The kernel provides an abstract terminal, like a Linux TTY. At first it is the UART; later it can be a virtual console (Alt+F1 / Alt+F2) or an xterm-like GUI window.
- Input depends on the video mode: in serial terminal mode it is bytes on UART RX; in GUI mode, keyboard and mouse events arrive over SPI and go straight to the GUI application; in games mode (tentative) they go straight to the game.
- kshell, the kernel shell, is built into the kernel and is the first thing built. It starts as a simple monitor (e.g. showing memory) and grows into a tool for inspecting the kernel (e.g. listing processes). It works from any terminal and keeps working if the shell or GUI crash.

### Drivers

Graphics card (SPI), SD card, Wi-Fi, audio DAC (I2S), real-time clock and the external I/O port.

## Built-in applications

### Shell

It talks only to the kernel terminal, never to the UART directly, so it runs unchanged everywhere. Typing a program's name looks in the current directory first, then in the directories listed in a PATH variable, as in DOS. Roadmap: kshell first, then a full shell on the serial terminal, then the same shell in an xterm-like GUI window.

### GUI

A separate application in the style of X on Linux, with a Windows-style API for programs. The graphics card does much of the drawing.

### C compiler

Runs on the ESP32 and produces ELF files for elf\_loader. Current plan (not final):

1. An Xtensa assembler, possibly inside TinyCC (xtensa-asm.c).
2. TinyCC as the C front end.
3. An Xtensa back end for TinyCC.

TinyCC's built-in linker plus elf\_loader's load-time linking should make a separate linker unnecessary. A simplified language of its own remains an alternative.

### Interpreted language

MicroPython is favored; Lua is the second choice.

## Compiler research

No ready-made compiler combines static typing, native code and running on the ESP32. The relevant candidates:

| Option | Runs on the ESP32? | Notes |
| --- | --- | --- |
| [xcc700](https://github.com/valdanylchuk/xcc700) | Yes | Tiny C subset (no for, switch, struct, preprocessor). Outputs ELF for elf\_loader. MIT. Reusable Xtensa emitter and ELF writer. |
| [TCC](https://bellard.org/tcc/) | Not yet | C89 and much of C99, \~100 KB. No Xtensa back end. Basis of the current plan. |
| [Eigen Compiler Suite](https://github.com/EigenCompilerSuite) | Unknown | Oberon and C++, with an Xtensa LX6 back end. Unknown: on-device size, LX7 support, ELF output. |
| lcc, chibicc | Not yet | C front ends that emit assembly text; need an Xtensa back end and assembler. |

Also checked and rejected: Esp32-gcc (host tool, CALL0 ABI), QBE (64-bit only), MicroPython viper (mostly bytecode), mcp\_forth (untyped), esp32-oberon-compiler (stalled), PicoC, Umka and WebAssembly (not native).

Fallback: an RP2350 board with 8 MB PSRAM (e.g. Adafruit Feather RP2350) in ARM mode, where a [TinyCC fork](https://github.com/matgla/tinycc) already compiles C on the board and outputs ELF. It lacks Wi-Fi, an SD slot and elf\_loader.

## Open questions

- [ ] File system: whether internal flash also holds user files.
- [ ] Shell: default PATH (e.g. including Z:/) and where environment variables are stored.
- [ ] Shell: name of the full shell.
- [ ] Memory: how to hook ESP-IDF's panic handling so a crashing process is killed instead of rebooting the chip.
- [ ] Memory: name of the fast allocator.
- [ ] IPC: mechanisms beyond queues (pipes, shared memory, signals), naming, and whether GUI messages use it.
- [ ] Networking: API for programs, and how Wi-Fi is configured.
- [ ] Graphics: who owns the SPI bus in each video mode, and how a game takes it over.
- [ ] GUI: window manager, message model and controls.
- [ ] Audio: API for programs, and the DAC model.
- [ ] Real-time clock chip.
- [ ] External I/O: buses and connector.
- [ ] C compiler: final path.
- [ ] Interpreted language: MicroPython or Lua.
- [ ] Directory names for the OS components.
- [ ] Which other ESP32 models to support.
